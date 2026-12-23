#!/usr/bin/env bash
# Exercise the generated C sender and C++ readers across the r2, r3 and r4 schema boundaries.
set -eu
H=$(cd "$(dirname "$0")/../.." && pwd)
HB=$(realpath "$1")
PB=$(realpath "$2")
# A build that was given a ready-made flatc has none of its own.
flatc="$HB/external/host_flatc/flatc"
[ -x "$flatc" ] || flatc=$(sed -n 's/^FLATBUFFERS_FLATC_EXECUTABLE:[A-Z]*=//p' "$HB/CMakeCache.txt")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
git -C "$H" show fork-bundle-20261210-r2:include/flatbuffers/parser/hyperhdr_request.fbs | sed 's/namespace hyperhdrnet/namespace legacy/' > old.fbs
"$flatc" -c -o . old.fbs
git -C "$H" show fork-bundle-20261212-r3:include/flatbuffers/parser/hyperhdr_request.fbs | sed 's/namespace hyperhdrnet/namespace previous/' > previous.fbs
"$flatc" -c -o . previous.fbs
git -C "$H" show fork-bundle-20261212-r4:include/flatbuffers/parser/hyperhdr_request.fbs | sed 's/namespace hyperhdrnet/namespace r4/' > r4.fbs
"$flatc" -c -o . r4.fbs
cat > send.c <<'C'
#include <stdio.h>
#include "hyperion_request_builder.h"
int main(int argc,char** argv) {
 flatbuffers_builder_t b;
 flatcc_builder_init(&b);
 uint8_t data[12]={5,8,7};
 flatbuffers_uint8_vec_ref_t img=flatcc_builder_create_type_vector(&b,data,argc==1?12:4);
 hyperionnet_Image_ref_t req;
 if(argc==1) {
  hyperionnet_RawImage_ref_t raw=hyperionnet_RawImage_create(&b,img,2,2);
  req=hyperionnet_Image_create(&b,hyperionnet_ImageType_as_RawImage(raw),-1,1,60050,2,7,1234,5,6,87,9,101,2500,930,59940,155,4,1);
 } else {
  flatbuffers_uint8_vec_ref_t uv=flatcc_builder_create_type_vector(&b,data,2);
  hyperionnet_NV12Image_ref_t raw=hyperionnet_NV12Image_create(&b,img,uv,2,2,2,2);
  req=hyperionnet_Image_create(&b,hyperionnet_ImageType_as_NV12Image(raw),-1,4,60050,2,7,1234,5,6,87,9,101,2500,930,59940,155,4,1);
 }
 hyperionnet_Request_create_as_root(&b,hyperionnet_Command_as_Image(req));
 size_t size;
 void *buf=flatcc_builder_finalize_buffer(&b,&size);
 fwrite(buf,1,size,stdout);
 flatcc_builder_free(buf);
 flatcc_builder_clear(&b);
}
C
cat > read.cpp <<'CPP'
#include <cassert>
#include <iostream>
#include "old_generated.h"
#include "previous_generated.h"
#include "r4_generated.h"
#include "hyperhdr_request_generated.h"
int main(){
 for(const char* file: {"rgb","nv12"}) {
  uint8_t data[512]; FILE* f=fopen(file,"rb");size_t n=fread(data,1,sizeof(data),f);fclose(f);
  flatbuffers::Verifier v(data,n),u(data,n);
  assert(legacy::VerifyRequestBuffer(v)&&hyperhdrnet::VerifyRequestBuffer(u));
  auto* image=hyperhdrnet::GetRequest(data)->command_as_Image();
  assert(image->capture_restarts()==2&&image->capture_errors()==7&&image->capture_fps_milli()==60050);
  flatbuffers::Verifier prev(data,n);
  assert(previous::VerifyRequestBuffer(prev));
  assert(previous::GetRequest(data)->command_as_Image()->capture_errors()==7);
  assert(image->capture_session()==1234 && image->capture_skipped()==5 && image->capture_waits()==6);
  assert(image->capture_last_wait_ms()==87 && image->capture_gaps()==9 && image->capture_last_gap_ms()==101);
  flatbuffers::Verifier fourth(data,n);
  assert(r4::VerifyRequestBuffer(fourth));
  assert(r4::GetRequest(data)->command_as_Image()->capture_session()==1234);
  assert(image->capture_range()==4 && image->capture_game());
  assert(image->capture_buffer_fps_milli()==59940 && image->capture_repeat_reads()==155);
  assert(image->capture_peak_ms()==2500 && image->capture_peak_age_ms()==930);
  auto* old=legacy::GetRequest(data)->command_as_Image();
  if (*file=='r') assert(image->capture_source()==1 && old->data_as_RawImage()->data()->size()==12);
  else assert(image->capture_source()==4 && old->data_as_NV12Image()->data_y()->size()==4);
 }
 flatbuffers::FlatBufferBuilder b;
 uint8_t p[]={4,5,6};
 auto raw=legacy::CreateRawImage(b,b.CreateVector(p,3),1,1);
 auto im=legacy::CreateImage(b,legacy::ImageType_RawImage,raw.Union(),-1);
 b.Finish(legacy::CreateRequest(b,legacy::Command_Image,im.Union()));
 auto image=hyperhdrnet::GetRequest(b.GetBufferPointer())->command_as_Image();
 assert(image->capture_range()==0 && !image->capture_game());
 assert(image->capture_source()==0 && image->data_as_RawImage()->data()->Get(1)==5);
 b.Clear();
 auto oldRaw=previous::CreateRawImage(b,b.CreateVector(p,3),1,1);
 auto oldIm=previous::CreateImage(b,previous::ImageType_RawImage,oldRaw.Union(),-1,1,60000,3,2);
 b.Finish(previous::CreateRequest(b,previous::Command_Image,oldIm.Union()));
 image=hyperhdrnet::GetRequest(b.GetBufferPointer())->command_as_Image();
 assert(image->capture_source()==1 && image->capture_session()==0 && image->capture_errors()==2);
 b.Clear();
 auto raw4=r4::CreateRawImage(b,b.CreateVector(p,3),1,1);
 auto im4=r4::CreateImage(b,r4::ImageType_RawImage,raw4.Union(),-1,1,60000,3,2,1234);
 b.Finish(r4::CreateRequest(b,r4::Command_Image,im4.Union()));
 image=hyperhdrnet::GetRequest(b.GetBufferPointer())->command_as_Image();
 assert(image->capture_session()==1234 && image->capture_peak_ms()==0 && image->capture_buffer_fps_milli()==0);
 std::cout<<"RGB & NV12 across r2, r3, r4 and current schemas passed\n";
}
CPP
gcc -I"$PB/fbs" -I"$PB/fbs/native/include" send.c "$PB/fbs/native/lib/libflatccrt.a" -o send
./send > rgb; ./send nv12 > nv12
g++ -std=c++20 -I"$H/external/flatbuffers/include" -I"$H/include/flatbuffers/parser" read.cpp -o read; ./read
