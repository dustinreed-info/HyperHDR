// Host fixture for power restoration. Includes are extracted from the two repositories by
// wled_shutdown.py. No device, timer, GPIO or network access is involved.
#include <QJsonObject>
#include <QJsonDocument>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "src/dependencies/json/ArduinoJson-v6.h"
#include "flags.inc"

using byte = uint8_t;
using String = std::string;
using std::max;
#define F(x) x
#define PSTR(x) x
#define sprintf_P std::sprintf
#define DEBUG_PRINTF_P(...) ((void)0)
#define constrain(value,low,high) std::clamp<int>((value),(low),(high))

struct DriverNetWled {
  bool _restoreConfig = true, _overrideBrightness = false, _useWledTimeout = true;
  int _brightnessLevel = 255;
  QJsonDocument _configBackup;
  QString getOnOffRequest(bool on) const;
};

struct Segment {
  bool freeze = false;
  void clear() {}
  bool isSelected() const { return true; }
  bool isActive() const { return true; }
};
struct Strip {
  uint16_t _transitionDur = 700, _brightness16 = 230 << 8;
  byte _poweringOnOff = 0;
  unsigned timebase = 0;
  Segment segment;
  #include "strip.inc"
  // The tested profile has brightness gamma disabled and a multiplier of 100%.
  void setBrightness16(uint16_t value) { _brightness16 = value; }
  void setBrightness(byte value, bool) { _brightness16 = uint16_t(value) << 8; }
  void setTransitionMode(bool) {}
  void trigger() {}
  void restartRuntime() {}
  void resetTimebase() {}
  void clearRealtimeRgb16() {}
  void fill(uint32_t) {}
  unsigned getFrameTime() { return 16; }
  unsigned getLastShow() { return 0; }
  bool hasRealtimeRgb16() { return false; }
  void show() {}
  unsigned getSegmentsNum() { return 1; }
  Segment& getSegment(int) { return segment; }
  Segment& getMainSegment() { return segment; }
  int getMainSegmentId() { return 0; }
  void setMainSegmentId(int) {}
  void waitForIt() {}
  void suspend() {}
  void resume() {}
  void purgeSegments() { std::abort(); }
  void makeAutoSegments(bool) { std::abort(); }
} strip;
enum { CALL_MODE_INIT, CALL_MODE_DIRECT_CHANGE, CALL_MODE_NOTIFICATION, CALL_MODE_NO_NOTIFY,
       CALL_MODE_NIGHTLIGHT, CALL_MODE_WS_SEND, NL_MODE_FADE, NL_MODE_COLORFADE, NL_MODE_SUN };
enum { REALTIME_MODE_INACTIVE, REALTIME_OVERRIDE_NONE = 0, REALTIME_OVERRIDE_ONCE, REALTIME_OVERRIDE_ALWAYS };
enum { REALTIME_MODE_GENERIC = 1, REALTIME_MODE_DDP = 8, BLACK = 0 };
uint32_t realtimeTimeout, simulatedTime, transitionStartTime;
byte realtimeMode;
bool realtimeHasWhite, e131NewData, e131NewDataPushed, useMainSegmentOnly, arlsForceMaxBri;
bool transitionActive, jsonTransitionOnce, stateChanged, nodeBroadcastEnabled;
bool nightlightActive, nightlightActiveOld, sendNotificationsRT, doReboot, doAdvancePlaylist, apActive, forceReconnect;
int realtimeIP[4], syncGroups, receiveGroups, currentPreset, currentPlaylist = -1, loadLedmap;
unsigned long presetsModifiedTime, nightlightDelayMs, nightlightStartTime;
byte realtimeOverride, bri, briLast, interfaceUpdateCallMode, blendingStyle, nightlightMode;
byte nightlightDelayMins, nightlightTargetBri, briNlT, presetCycCurr;
uint16_t briT16, briOld16, transitionDelay;
uint32_t millis() { return simulatedTime; }
void clearDdpPending() {}
bool deferDdpRepeat(uint32_t) { return false; }
void setValuesFromFirstSelectedSeg() {}
void notify(int) {}
void sendSysInfoUDP() {}
namespace UsermodManager { void onStateChange(byte) {} void readFromJsonState(JsonObject) {} }
namespace BusManager {
  void updateGammaUse() {}
  bool canAllShow() { return true; }
  bool needsRealtimeDitherRefresh(bool) { return false; }
}
// No presets, playlists, effect changes or API extensions are expected in this scenario.
void realtimeLock(int) { std::abort(); }
void setTimeFromAPI(unsigned long) { std::abort(); }
void parseNumber(const char*, byte&, byte, byte) { std::abort(); }
void savePreset(byte, const char*, JsonObject) { std::abort(); }
void deletePreset(byte) { std::abort(); }
void handleSet(void*, String, bool) { std::abort(); }
void applyPreset(byte, byte) { std::abort(); }
bool loadPlaylist(JsonObject, byte) { std::abort(); }
void unloadPlaylist() { std::abort(); }
void removeCustomPalette(int) { std::abort(); }
void loadCustomPalettes() { std::abort(); }
bool deserializeSegment(JsonObject, int, byte) { std::abort(); }
struct WLED {
  static WLED& instance() { std::abort(); }
  void initAP() {}
};
struct { void stop() { std::abort(); } } dnsServer;
struct { bool exists(const char*) { std::abort(); } void remove(const char*) { std::abort(); } } WLED_FS;
struct { void softAPdisconnect(bool) { std::abort(); } } WiFi;
bool getVal(JsonVariant, byte&, byte = 0, byte = 255);
#include "functions.inc"

// Deliver one REST body as it would reach the controller JSON API.
static void receive(const QByteArray& body) {
  StaticJsonDocument<2048> doc;
  assert(!deserializeJson(doc, body.constData()));
  deserializeState(doc.as<JsonObject>(), CALL_MODE_DIRECT_CHANGE, 0);
}

// Start with a stable live session, restore an originally off profile and optionally
// repeat the immediate off during the 700 ms fade. Observe well past any transition.
static uint16_t replay(const QByteArray& body, int duplicateAt, bool requireDark = false,
                       bool forceUpdate = false) {
  strip = Strip{};
  simulatedTime = 0;
  bri = briLast = 230;
  briT16 = briOld16 = uint16_t(bri) << 8;
  realtimeMode = true;
  transitionDelay = 700;
  transitionActive = stateChanged = jsonTransitionOnce = false;
  receive(body);
  assert(!bri && !realtimeMode && briLast == 230);
  if (requireDark) assert(strip.getBrightness16() == 0);
  for (simulatedTime = 1; simulatedTime <= 3000; ++simulatedTime) {
    handleTransitions();
    if (int(simulatedTime) == duplicateAt)
      receive(forceUpdate
        ? R"({"on":false,"live":false,"tt":0,"nl":{},"udpn":{"nn":true}})"
        : R"({"on":false,"live":false,"tt":0,"udpn":{"nn":true}})");
    if (requireDark) assert(strip.getBrightness16() == 0);
    assert(!bri && briLast == 230);
  }
  return strip.getBrightness16();
}

void checkEstimate(uint16_t brightness, uint32_t rgb, int low, int high);

// Exercise the same timer expiry after a normal stop and a lost sender. During
// the second half a room controller can change brightness without a sender PUT.
static void checkHandoff(byte initial, bool adjust, bool resume, uint32_t start) {
  strip = Strip{};
  bri = initial;
  briLast = initial ? initial : 230;
  briT16 = briOld16 = uint16_t(initial) << 8;
  strip.setBrightness16(briT16);
  realtimeMode = realtimeTimeout = 0;
  transitionActive = stateChanged = jsonTransitionOnce = false;
  transitionDelay = 700;
  const byte expected = adjust ? 75 : initial;
  const int finalPacket = resume ? 3700 : 1000;
  for (int elapsed = 0; elapsed <= finalPacket + 4000; ++elapsed) {
    simulatedTime = start + elapsed;
    if (elapsed == 0 || elapsed == 1000 || elapsed == finalPacket)
      realtimeLock(2500, REALTIME_MODE_DDP);
    if (adjust && elapsed == 500) receive(R"({"bri":75,"on":true})");
    tickRealtime();
    handleTransitions();
    if (elapsed == 400) {
      assert(bri == initial);
      assert(strip.getBrightness16() == (uint16_t(briLast) << 8));
    }
    if (elapsed <= finalPacket + 2500)
      assert(realtimeMode == REALTIME_MODE_DDP);
    if (elapsed == finalPacket + 2501 + (expected ? 400 : 700))
      assert(!realtimeMode && !realtimeTimeout);
  }
  assert(!transitionActive && bri == expected);
  assert(strip.getBrightness16() == (uint16_t(expected) << 8));
}

int main() {
  DriverNetWled driver;
  const QJsonObject saved{{"on",false},{"bri",230},{"transition",7},{"bs",0},{"ps",-1},
                          {"live",false},{"nl",QJsonObject{{"on",false}}}};
  driver._configBackup = QJsonDocument(saved);
  const auto previous = driver._configBackup.toJson(QJsonDocument::Compact);
  const auto current = driver.getOnOffRequest(false).toUtf8();
  auto expected = saved;
  expected["tt"] = 0;
  assert(QJsonDocument::fromJson(current).object() == expected);
  assert(driver._configBackup.object() == saved);
  driver._useWledTimeout = false;
  assert(driver.getOnOffRequest(false).toUtf8() == previous);
  driver._useWledTimeout = true;
  for (QJsonValue value : {QJsonValue(true), QJsonValue("false"), QJsonValue(QJsonValue::Undefined)}) {
    auto other = saved;
    other.insert("on", value);
    driver._configBackup.setObject(other);
    assert(QJsonDocument::fromJson(driver.getOnOffRequest(false).toUtf8()).object() == other);
  }
  assert(!replay(current, -1, true) && strip.getTransition() == 700);
  assert(!replay(previous, -1));
  assert(!replay(previous, 750));
  assert(replay(previous, 125) > 0 && transitionActive && strip.getTransition() == 0);
  std::printf("Previous restore, duplicate at 125 ms, brightness after 3 s %.3f/255\n",
              strip.getBrightness16() / 256.);
  checkEstimate(replay(previous, 124), 0xffffff, 1456, 1456);
  checkEstimate(replay(previous, 125), 0xffffff, 1453, 1454);
  checkEstimate(replay(previous, 125), 0, 266, 266);
  checkEstimate(replay(current, 125, true), 0xffffff, 266, 266);
  int oldFailures = 0, newFailures = 0;
  for (int delay = 1; delay <= 750; ++delay) {
    oldFailures += replay(previous, delay) > 0;
    newFailures += replay(current, delay, true) > 0 || transitionActive || strip.getTransition() != 700;
    // Explicit state refresh also finishes a transition started by the old sender.
    assert(!replay(previous, delay, false, true) && !transitionActive && strip.getTransition() == 700);
  }
  std::printf("Stuck cases out of 750 offsets, old %d, candidate %d\n", oldFailures, newFailures);
  for (uint32_t start : {0U, UINT32_MAX - 2000U})
    for (byte initial : {0, 185})
      for (bool adjust : {false, true})
        for (bool resume : {false, true})
          checkHandoff(initial, adjust, resume, start);
  std::puts("16 timed DDP handoffs passed, including off, brightness changes, re-entry and clock rollover");
  return newFailures || oldFailures != 699;
}
