#include "../native/Rgba.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>

// Validate padded and unaligned input. Trailing row padding may be absent on real devices.
static void verify(int width, int height, int pixel) {
  int row = width * pixel + 15;
  std::vector<uint8_t> bytes(row*(height-1) + (width-1)*pixel+4, 0xff);
  std::vector<uint8_t> out(width*height*3);
  auto submit = [&](bool previous = true) {
    return capture::pack(bytes.data(),bytes.size(),width,height,row,pixel,out.data(),out.size(),previous);
  };
  for (int y=0; y<height; y++)
    for (int x=0; x<width; x++)
      for (int c=0; c<3; c++) bytes[row*y+x*pixel+c]=c+1;
  assert(submit(false)==2);
  assert(submit()==3);
  bytes[3]=0;
  bytes[row-1]=0;
  assert(submit()==3);
  bytes[bytes.size()-2]=4;
  assert(submit()==0 && out.back()==4 && out[0]==1 && out[1]==2);
  assert(submit()==1);
  assert(capture::pack(bytes.data(),bytes.size()-1,width,height,row,pixel,out.data(),out.size(),true)==-1);
  assert(capture::pack(bytes.data(),bytes.size(),width,height,row,pixel,out.data(),out.size()-1,true)==-1);
  assert(capture::pack(bytes.data(),bytes.size(),width,height,width*pixel-1,pixel,out.data(),out.size(),true)==-1);
  assert(capture::pack(bytes.data(),bytes.size(),width,height,row,3,out.data(),out.size(),true)==-1);
}

// Exercise the measured indicator footprint through both padded pixel layouts.
static void indicator(int width, int pixel) {
  const int height=width*9/16, stride=width*pixel+12;
  std::vector<uint8_t> in(stride*height,0), out(width*height*3);
  auto read=[&] {
    return capture::pack(in.data(),in.size(),width,height,stride,pixel,out.data(),out.size(),true);
  };
  const int left=613*width/640, right=(632*width+639)/640;
  const int top=8*height/360, bottom=(20*height+359)/360;
  assert(read()==(capture::BLACK|capture::REPEAT));
  in[top*stride+left*pixel]=190;
  assert(read()==0);
  for (int y=top;y<bottom;y++)
    for (int x=left;x<right;x++) in[stride*y+pixel*x+1]=170;
  assert(read()==capture::INDICATOR_ONLY);
  assert(out[3*(top*width+left)]==190);
  assert(read()==(capture::REPEAT|capture::INDICATOR_ONLY));
  for (int offset : {0,top*stride+(left-2)*pixel,top*stride+(right+1)*pixel,
                     (height/2)*stride+width/2*pixel,(height-1)*stride+(width-1)*pixel}) {
    in[offset+2]=4;
    assert(read()==0);
    assert(read()==capture::REPEAT);
    in[offset+2]=0;
    assert(read()==capture::INDICATOR_ONLY);
  }
  for (uint8_t code : {14,15,16,17,18}) {
    std::fill(in.begin(),in.end(),code);
    assert(read()==0);
    for (int y=top;y<bottom;y++)
      for (int x=left;x<right;x++) in[stride*y+pixel*x+1]=170;
    const int flags=code>=15 && code<=17 ? capture::INDICATOR_ONLY|capture::FLAT_GRAY : 0;
    assert(read()==flags && out[0]==code);
    assert(read()==(flags|capture::REPEAT));
    for (int offset : {0, (height/2)*stride+width/2*pixel, (height-1)*stride+(width-1)*pixel}) {
      in[offset+1]=code+1;
      assert(read()==0);
      in[offset+1]=code;
      assert(read()==flags);
    }
  }
}

// Replay R11's decoded RGB traces through the Android stride adapter, before the production mapper.
static void trace(const char* file) {
  std::ifstream input(file,std::ios::binary);
  constexpr int width=640, height=360, stride=width*4+64;
  std::vector<uint8_t> src(width*height*3), converted(src.size()), padded(stride*height,0x88);
  int count=0;
  while (input.read(reinterpret_cast<char*>(src.data()),src.size())) {
    for (int y=0; y<height; ++y)
      for (int x=0; x<width; ++x) memcpy(&padded[y*stride+x*4],&src[(y*width+x)*3],3);
    const int flags=capture::pack(padded.data(),padded.size(),width,height,stride,4,converted.data(),converted.size(),count>0);
    assert(flags>=0 && !(flags & capture::INDICATOR_ONLY));
    assert(src==converted);
    count++;
  }
  assert(count==390 && !input.gcount());
  std::cout << count << " Afterglow frames identical to decoded RGB source\n";
}

int main(int argc, char** argv) {
  for (int w:{1,15,16,17,256,384,512,640,768}) for (int p:{4,8}) verify(w,8,p);
  for (int w:{256,384,512,640,768}) for (int p:{4,8}) indicator(w,p);
  std::cout << "Indicator and isolated scene pixels passed at five resolutions and two strides\n";
  for (int i=1; i<argc; i++) trace(argv[i]);
  std::cout << "RGBA stride, bounds, duplicate, darkness and channel tests passed\n";
}
