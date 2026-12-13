"""Exercise WLED power requests with the real Qt JSON types and driver method."""
import json
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
driver = root / 'sources/led-drivers/net/DriverNetWled.cpp'
schema = json.loads((root / 'sources/led-drivers/schemas/schema-wled.json').read_text())
option = schema['properties']['useWledTimeout']
assert option['default'] is False and option['options']['dependencies'] == {'useDdp': True}
stream = schema['properties']['wledStreamOnly']
assert stream['default'] is False
assert stream['options']['dependencies'] == {'useDdp': True, 'useWledTimeout': True}
source = driver.read_text()
helper = source.index('int wledHandoffMs(')
helper_end = source.index('\n\t}', helper) + 3
start = source.index('QString DriverNetWled::getOnOffRequest(')
end = source.index('\n}', start) + 2
harness = """
#include <QJsonDocument>
#include <QJsonObject>
#include <cassert>

struct DriverNetWled {
    bool _restoreConfig = false, _overrideBrightness = false, _useWledTimeout = false;
    int _brightnessLevel = 250;
    QJsonDocument _configBackup;
    QString getOnOffRequest(bool isOn) const;
};
""" + source[helper:helper_end] + source[start:end] + """
int main() {
    auto handoff = [](QJsonValue enabled, QJsonValue timeout) {
        QJsonObject live{{"en", enabled}, {"timeout", timeout}};
        return wledHandoffMs(QJsonObject{{"if", QJsonObject{{"live", live}}}});
    };
    assert(wledHandoffMs({}) == 0);
    assert(handoff(false, 25) == 0);
    assert(handoff("true", 25) == 0);
    assert(handoff(true, "25") == 0);
    assert(handoff(true, 25.5) == 0);
    for (int t : {-1, 0, 650, 651}) assert(handoff(true, t) == 0);
    for (int t : {1, 25, 649}) assert(handoff(true, t) == t * 100);
    DriverNetWled driver;
    for (bool timeout : {false, true})
        for (bool brightness : {false, true})
            for (bool restore : {false, true}) {
                driver._restoreConfig = restore;
                driver._overrideBrightness = brightness;
                driver._useWledTimeout = timeout;
                driver._configBackup = QJsonDocument(QJsonObject{{"on", true}, {"bri", 75}, {"live", false}});
                auto on = QJsonDocument::fromJson(driver.getOnOffRequest(true).toUtf8()).object();
                assert(on["on"].toBool() && on.contains("live") != timeout);
                if (!timeout) assert(on["live"].toBool());
                assert(on.contains("bri") == brightness);
                if (brightness) assert(on["bri"].toInt() == 250);
                auto off = QJsonDocument::fromJson(driver.getOnOffRequest(false).toUtf8()).object();
                assert(off.contains("live") && !off["live"].toBool());
                if (restore) assert(off == driver._configBackup.object());
                else assert(!off["on"].toBool() && !off.contains("bri"));
                driver._configBackup = QJsonDocument(QJsonObject{{"on", false}, {"bri", 42}, {"transition", 7}});
                auto savedOff = QJsonDocument::fromJson(driver.getOnOffRequest(false).toUtf8()).object();
                assert(savedOff.contains("tt") == (timeout && restore));
                if (timeout && restore) assert(savedOff["tt"].toInt(-1) == 0);
                if (restore) assert(savedOff["transition"].toInt() == 7 && savedOff["bri"].toInt() == 42);
                assert(!driver._configBackup.object().contains("tt"));
            }
}
"""
qt = 'Qt6Core' if not subprocess.call(['pkg-config', '--exists', 'Qt6Core']) else 'Qt5Core'
flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', qt], text=True).split()
with tempfile.TemporaryDirectory() as tmp:
    exe = str(Path(tmp) / 'power')
    subprocess.run(['g++', '-std=c++20', '-fPIC', '-o', exe, '-x', 'c++', '-', *flags], input=harness, text=True, check=True)
    subprocess.run([exe], check=True)
print('All 8 combinations of timeout, brightness override and original state restoration passed.')
print('12 stream-only timeout cases passed, including disabled, missing and indefinite values.')
