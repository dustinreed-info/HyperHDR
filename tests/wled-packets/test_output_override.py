"""Exercise the actual refresh, shutdown and identification methods with a fake clock."""
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[2]
source = (root / "sources/led-drivers/LedDevice.cpp").read_text()


def method(name):
    start = source.index(name + "(")
    return source[start:source.index("\n}", start) + 2]


fixture = r'''
#include <linalg.h>
#include <led-drivers/net/DdpPacing.h>
#include <atomic>
#include <cassert>
#include <functional>
#include <memory>
#include <vector>
#define Debug(...)
#define Warning(...)
using namespace linalg::aliases;
using Frame = std::vector<float3>;
using SharedOutputColors = std::shared_ptr<Frame>;
struct InternalClock {
    static inline long long time = 100;
    static long long now() { return time; }
};
struct QJsonObject {
    int index;
    QJsonObject operator[](const char*) const { return *this; }
    int toInt(int) const { return index; }
};
namespace Qt { constexpr int PreciseTimer = 0; }
struct QTimer {
    static inline std::vector<std::function<void()>> jobs;
    static void singleShot(int, int, void*, std::function<void()> fn) { jobs.push_back(fn); }
};
struct LedDevice {
    SharedOutputColors _lastLedValues = std::make_shared<Frame>(165,float3{.7f,.1f,.5f});
    SharedOutputColors _overrideColors, last;
    int _blinkIndex = -1, _blinkTime = 0;
    std::atomic<bool> _newFrame2Send{false}, _signalTerminate{false};
    bool _isRefreshEnabled = true, _isEnabled = true, _isOn = true;
    bool _isDeviceReady = true, _isDeviceInError = false, busy = false;
    struct Stats { int frames; } _computeStats{};
    void disableDevice(bool) { _isEnabled = false; }
    bool deferRefresh(const Frame&) { return busy; }
    int write(SharedOutputColors c) { last = c; return 1; }
    SharedOutputColors blackFrame(size_t);
    int rewriteLEDs();
    int writeBlack(int);
    void identifyLed(const QJsonObject&);
};
''' + '\n'.join(method(sig) for sig in ('SharedOutputColors LedDevice::blackFrame',
    'int LedDevice::rewriteLEDs', 'int LedDevice::writeBlack', 'void LedDevice::identifyLed')) + r'''
int main() {
    LedDevice s;
    const auto original = s._lastLedValues;
    const auto colors = *original;
    assert(s.rewriteLEDs() == 1 && s.last == original);
    s.busy = true;
    s.identifyLed({2});
    const auto first = s.last;
    assert(*original == colors && (*first)[2] == float3(1,0,0));
    assert(QTimer::jobs.size() == 3);
    for (int i = 0; i < 2; ++i) {
        InternalClock::time += 1500;
        QTimer::jobs[i]();
        assert((*s.last)[2][i+1] == 1 && (*s.last)[1] == float3(0.f));
    }
    assert((*first)[2] == float3(1,0,0) && *original == colors);
    s._lastLedValues = std::make_shared<Frame>(165,float3(.2f));
    InternalClock::time += 1500;
    QTimer::jobs[2]();
    assert(s.last == s._lastLedValues && s._blinkIndex < 0);
    assert(s.rewriteLEDs() == 0);
    s._isRefreshEnabled = false;
    s.identifyLed({7});
    InternalClock::time += 40;
    s.identifyLed({8});
    QTimer::jobs[3]();
    assert((*s.last)[8] == float3(1,0,0));
    s.identifyLed({-1});
    assert(s.last == s._lastLedValues);
    s.identifyLed({165});
    assert(s.last == s._lastLedValues);
    assert(s.writeBlack(2) == 1 && *s.last == Frame(165,float3(0.f)));
    assert(*s._lastLedValues == Frame(165,float3(.2f)));
    s._signalTerminate = true;
    s._isRefreshEnabled = true;
    s.rewriteLEDs();
    assert(!s._isEnabled && *s.last == Frame(165,float3(0.f)));
    assert(*s._lastLedValues == Frame(165,float3(.2f)));

    Frame dark(165,float3(1.f/8192.f)), black(165,float3(0.f));
    assert(DdpPacing::priority(black,dark) && DdpPacing::priority(dark,black));
    assert(!DdpPacing::priority(dark,dark) && !DdpPacing::priority(black,black));
    assert(DdpPacing::priority(Frame{},dark));
    auto changed = dark;
    changed[164].z += 0.25f;
    assert(DdpPacing::priority(dark,changed));
    changed = dark;
    for (int i = 0; i < 20; ++i) changed[i].x = .07f;
    assert(!DdpPacing::priority(dark,changed));
    changed[20].y = .07f;
    assert(DdpPacing::priority(dark,changed));
    assert(!DdpPacing::priority(dark,Frame(165,float3(.04f))));
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = str(Path(folder) / "refresh")
    subprocess.run(["g++", "-std=c++20", "-Iinclude", "-Iexternal/linalg", "-g", "-no-pie",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-x", "c++", "-", "-o", exe], cwd=root, input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)
print('Refresh, manual identification, restore, retained frames, blackouts and scene priority passed')
