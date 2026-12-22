"""Run WLED pacing against a simulated socket queue and the actual write dispatch."""
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[2]
source = (root / 'sources/led-drivers/net/DriverNetWled.cpp').read_text()


def method(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]


fixture = r'''
#include <algorithm>
#include <atomic>
#include <cassert>
#include <memory>
#include <utility>
#include <vector>
#include <linalg.h>
#include <led-drivers/net/DdpPacing.h>
#include <utils/FrameIntervals.h>
#define TIOCOUTQ 1
int queueBytes = 2304;
int ioctl(int, int, int* result) { *result = queueBytes; return queueBytes < 0 ? -1 : 0; }
using Frame = std::vector<linalg::aliases::float3>;
using SharedOutputColors = std::shared_ptr<Frame>;
struct Mock {
    int socketDescriptor() { return 1; }
    uint32_t ms = 8;
    uint32_t age() const { return ms; }
    void submitted() {}
    int intensity=0, white=0; bool balance=false;
    template<class... Args> void offer(Args...) {}
    const Mock& active() { return *this; }
    int render(const Frame&,int,int) { return 0; }
    template<class... Args> void renderRgbwFrame(Args...) {}
};
struct DriverNetWled {
    Frame _lastPacedFrame;
    DdpPacing::QueuePressure _pressure;
    bool _useDdp=true, _ddp16bit=true, _enable_ice_rgbw=true;
    std::atomic<unsigned> _sent{1};
    unsigned _ledCount=165, _queueBusy=0, _paced=0, _priorityWrites=0;
    int _currentInterval=8, _colorOrder=0, _ice_white_mixer_threshold=0, _ice_white_led_intensity=0, _ice_white_temperatur=0;
    std::atomic<bool> _adaptiveDdp{true};
    std::atomic<int> _peakQueued{-1};
    std::vector<uint8_t> _rgbwBuffer;
    Mock _preview, _submissions, _infiniteColorEngineRgbw, *_studio=&_preview, *_udpSocket=&_preview;
    void setLedCount(int n) { _ledCount=n; }
    int result=0;
    int writeDdpRgbw64(int) { return result; }
    int writeDdpRgb48(const Frame&) { return result; }
    int writeRawChannels(const uint8_t*,size_t,bool) { return result; }
    bool deferRefresh(const Frame&);
    std::pair<bool,int> writeInfiniteColors(SharedOutputColors);
};
''' + method('bool DriverNetWled::deferRefresh') + '\n' + method(
    'std::pair<bool, int> DriverNetWled::writeInfiniteColors') + r'''
int main() {
    DriverNetWled d;
    auto colors=std::make_shared<Frame>(165, linalg::aliases::float3(.4f));
    assert(!d.deferRefresh(*colors));
    d.writeInfiniteColors(colors);
    assert(d.deferRefresh(*colors));
    (*colors)[2].x=1;
    assert(!d.deferRefresh(*colors));
    d.writeInfiniteColors(colors);
    auto black=std::make_shared<Frame>(165,linalg::aliases::float3(0.f));
    assert(!d.deferRefresh(*black));
    d.writeInfiniteColors(black);
    assert(!d.deferRefresh(*colors));
    d.result=-1;
    d.writeInfiniteColors(colors);
    assert(!d.deferRefresh(*colors));
    d.result=0;
    d.writeInfiniteColors(colors);
    assert(d.deferRefresh(*colors));
    assert(d._priorityWrites==5 && d._paced==2);
    for (int i : {0, -1}) { queueBytes=i; assert(!d.deferRefresh(*colors)); }
    queueBytes=2304;
    d._submissions.ms=24;
    assert(!d.deferRefresh(*colors));
    d._submissions.ms=8;
    d._adaptiveDdp=false;
    assert(!d.deferRefresh(*colors));
    d._adaptiveDdp=true;
    d._currentInterval=12;
    assert(!d.deferRefresh(*colors));
    d._currentInterval=8;
    colors->resize(181);
    assert(!d.deferRefresh(*colors));
    d.writeInfiniteColors(colors);
    assert(d._lastPacedFrame.empty());
    assert(d._priorityWrites==5 && d._paced==2);
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe = str(Path(temp) / 'priority')
    subprocess.run(['g++', '-std=c++20', '-Iinclude', '-Iexternal/linalg', '-no-pie',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-x', 'c++', '-', '-o', exe],
                   cwd=root, input=fixture, text=True, check=True)
    subprocess.run([exe], check=True)
    # Compile the fallback on hosts with the Linux ioctl too.
    unsupported = fixture.replace('#define TIOCOUTQ 1', '#undef TIOCOUTQ')
    subprocess.run(['g++', '-std=c++20', '-Iinclude', '-Iexternal/linalg', '-fsyntax-only',
                    '-x', 'c++', '-'], cwd=root, input=unsupported, text=True, check=True)
print('Busy queue, flash, one-tick blackout, input reuse, write failure, multi-packet and fallback passed')
