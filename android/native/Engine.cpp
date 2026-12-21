#include "HyperHdrDaemon.h"
#include <db/AuthTable.h>
#include <db/SettingsTable.h>
#include <flatbuffers/server/FlatBuffersServer.h>
#include <utils/AndroidCapture.h>
#include <utils/GlobalSignals.h>
#include <image/ColorRgb.h>
#include <QDir>
#include <QTimer>
#include <jni.h>
#include <android/log.h>
#include <array>
#include <mutex>

namespace {
std::mutex gate;
FlatBuffersServer* sink = nullptr;
QCoreApplication* loop = nullptr;
bool cancelled = false;
std::atomic<unsigned> generation{0};
std::atomic<int> port{0};
// Wire values shared with SignalState.java.
constexpr int PROJECTION = 1, SONY_HDMI = 8, VIDEO_ZONES = 23, EDGE_COLORS = 24;

// All four inputs use the same expiring priority and queued-frame generation.
constexpr bool pictureSource(int source) {
  return source == PROJECTION || source == SONY_HDMI || source == VIDEO_ZONES || source == EDGE_COLORS;
}
// Live preview, the muxer and the LUT worker can each retain a picture. Drop on exhaustion.
std::array<std::unique_ptr<Image<ColorRgb>>, 5> pool;
}

// Detach before Qt starts deleting worker threads so JNI cannot target a dead QObject.
void AndroidCapture::bind(FlatBuffersServer* input) {
  std::lock_guard lock(gate);
  sink = input;
}

static void initializeAssets() { Q_INIT_RESOURCE(resources); }

// The native daemon lives in a dedicated Android service process. Keep argv valid until exec returns.
extern "C" JNIEXPORT void JNICALL
Java_info_dustinreed_ambilight_Output_run(JNIEnv* env, jclass, jstring root, jstring password) {
  char name[] = "HyperHDR";
  char* argv[] = {name, nullptr};
  int argc = 1;
  try {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("HyperHDR");
    QCoreApplication::setApplicationVersion(HYPERHDR_VERSION);
    initializeAssets();
    const auto fromJava = [env](jstring s) {
      const jchar* chars = env->GetStringChars(s, nullptr);
      if (!chars) return QString();
      auto result = QString::fromUtf16(reinterpret_cast<const char16_t*>(chars), env->GetStringLength(s));
      env->ReleaseStringChars(s, chars);
      return result;
    };
    const QString path = fromJava(root), secret = fromJava(password);
    if (path.isEmpty() || secret.size() < 12 || !QDir(path).mkpath("db")) throw std::runtime_error("Invalid private storage");
    DBManager::initializeDatabaseFilename(QFileInfo(path + "/db/hyperhdr.db"), false);
    AuthTable auth;
    if (!auth.userExist(hyperhdr::DEFAULT_CONFIG_USER) && !auth.createUser(hyperhdr::DEFAULT_CONFIG_USER, secret))
      throw std::runtime_error("Cannot initialize administrator");
    SettingsTable settings(0);
    if (!settings.recordExist("flatbufServer"))
      settings.createSettingsRecord("flatbufServer", R"({"enable":false,"hdrToneMapping":false})");
    if (!settings.recordExist("network"))
      settings.createSettingsRecord("network", R"({"apiAuth":true,"localApiAuth":true,"localAdminAuth":true})");
    HyperHdrDaemon daemon(path, &app, false, false, {}, false);
    QTimer monitor;
    QObject::connect(&monitor, &QTimer::timeout, &app, [&daemon] { port = daemon.getWebPort(); });
    monitor.start(1000);
    {
      std::lock_guard lock(gate);
      loop = &app;
      if (cancelled) QTimer::singleShot(0, &app, &QCoreApplication::quit);
    }
    app.exec();
    std::lock_guard lock(gate);
    loop = nullptr;
    pool = {};
    port = 0;
  } catch (const std::exception& e) {
    std::lock_guard lock(gate);
    sink = nullptr;
    loop = nullptr;
    port = -1;
    __android_log_print(ANDROID_LOG_ERROR, "AmbilightTV", "Daemon startup: %s", e.what());
  }
}

// The Qt event owns a copy of the shared image handle. No Java or ImageReader pointer escapes JNI.
extern "C" JNIEXPORT jboolean JNICALL
Java_info_dustinreed_ambilight_Output_push(JNIEnv* env, jclass, jobject buffer, jint width, jint height, jint source) {
  if (!pictureSource(source)) return false;
  if (!buffer || width < 2 || height < 2 || width > 768 || height > 432) return false;
  const int bytes = width * height * 3;
  if (env->GetDirectBufferCapacity(buffer) != bytes) return false;
  const void* src = env->GetDirectBufferAddress(buffer);
  std::lock_guard lock(gate);
  if (!src || !loop || !sink || cancelled) return false;
  for (auto& slot : pool) {
    if (slot && !slot->hasExclusiveStorage()) continue;
    if (!slot || int(slot->width()) != width || int(slot->height()) != height)
      slot = std::make_unique<Image<ColorRgb>>(width, height);
    std::memcpy(slot->rawMem(), src, bytes);
    AndroidCapture::status = source;
    return QMetaObject::invokeMethod(sink, [target = sink, image = *slot, session = generation.load(), source] {
      if (session != generation.load()) return;
      target->handlerImportFromProto(AndroidCapture::PRIORITY, 1500, image,
        source == SONY_HDMI ? QStringLiteral("Sony HDMI 2") :
        source == EDGE_COLORS ? QStringLiteral("HDMI edge colors") :
        source == VIDEO_ZONES ? QStringLiteral("Video color zones") : QStringLiteral("Android MediaProjection"));
    }, Qt::QueuedConnection);
  }
  return false;
}

// End only the shared Android priority. Other authorized inputs stay live.
extern "C" JNIEXPORT void JNICALL
Java_info_dustinreed_ambilight_Output_idle(JNIEnv*, jclass, jint reason) {
  std::lock_guard lock(gate);
  const auto previous = AndroidCapture::status.exchange(reason);
  if (!pictureSource(previous)) return;
  ++generation;
  if (sink && loop && !cancelled)
    QMetaObject::invokeMethod(sink, [] {
      emit GlobalSignals::getInstance()->SignalClearGlobalInput(AndroidCapture::PRIORITY, false);
    }, Qt::QueuedConnection);
}

// Report actual completed mapping, queued preview JPEGs and completed local DDP submissions.
extern "C" JNIEXPORT jintArray JNICALL
Java_info_dustinreed_ambilight_Output_stats(JNIEnv* env, jclass) {
  using namespace AndroidCapture;
  const jint values[] = {port.load(), int(processed.load()), int(previewed.load()), int(transmitted.load())};
  auto result = env->NewIntArray(4);
  if (result) env->SetIntArrayRegion(result, 0, 4, values);
  return result;
}

extern "C" JNIEXPORT void JNICALL
Java_info_dustinreed_ambilight_Output_quit(JNIEnv*, jclass) {
  std::lock_guard lock(gate);
  cancelled = true;
  if (loop) QMetaObject::invokeMethod(loop, &QCoreApplication::quit, Qt::QueuedConnection);
}
