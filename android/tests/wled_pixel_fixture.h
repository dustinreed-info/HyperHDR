#pragma once
#include <cstdint>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
using byte = uint8_t;
#include "colors.inc"
namespace {
static bool realtimeMode=false, realtimeOverride=false, realtimeHasWhite=false;
unsigned approximateKelvinFromRGB(uint32_t) { std::abort(); }
void getKelvinBalanceLinearQ16(int16_t,uint16_t*) { std::abort(); }
void translateLegacyColorOrder(uint32_t&,CctPixel&,int,int,int,int) { std::abort(); }
struct BusManager { static constexpr bool _useABL=true; };
struct Sink {
  uint32_t rgb = 0;
  uint16_t whites = 0;
  uint8_t getBusBri() { std::abort(); }
  void setPixelColor(unsigned, uint32_t c, uint16_t w) {
    rgb = c;
    whites = w;
  }
};
struct Bus {
  static inline bool adaptiveWhite=false;
  static inline int16_t _cct=105,_cctBlend=0;
  static constexpr unsigned _autoWhiteMode=0,_gAWM=2;
  bool _hasCCT=true;
  static void calculateCCTQ8(uint16_t,uint32_t,int16_t,uint16_t&,uint16_t&);
  void autoWhiteCalcQ8(uint16_t&,uint16_t&,uint16_t&,uint16_t&,uint16_t&,uint16_t&,int16_t,uint32_t) const;
};
struct BusDigital: Bus {
  Sink sink, *_busPtr=&sink;
  uint16_t _bri16;
  uint8_t _ditherBits=3, _ditherPhase=0;
  uint32_t _colorSum=0;
  uint16_t _milliAmpsTotal=0, count=0;
  uint16_t getLength() const {return count;}
  void estimateCurrent();
  static constexpr uint8_t _milliAmpsPerLed=55, _type=32, _protocolType=32, _colorOrder=0;
  bool _isSoftwareDimmed=true,_hasColorOrderMap=false;
  struct { int getPixelColorOrder(unsigned,int){std::abort();} } _colorOrderMap;
  bool hasWhite(){return true;}
  bool hasCCT(){return true;}
  bool is16bit(){return false;}
  void encodePixelQ8(unsigned,unsigned,uint16_t,uint16_t,uint16_t,uint16_t,uint32_t);
};
#include "power.inc"
} // namespace
