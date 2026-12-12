#!/usr/bin/env bash
# Exercise the generated C sender and C++ readers across the r2 schema boundary.
set -eu
H=$(cd "$(dirname "$0")/../.." && pwd)
HB=$(realpath "$1")
PB=$(realpath "$2")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
git -C "$H" show fork-bundle-20261210-r2:include/flatbuffers/parser/hyperhdr_request.fbs | sed 's/namespace hyperhdrnet/namespace legacy/' > old.fbs
"$HB/external/host_flatc/flatc" -c -o . old.fbs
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
  req=hyperionnet_Image_create(&b,hyperionnet_ImageType_as_RawImage(raw),-1,1,60050,2,7);
 } else {
  flatbuffers_uint8_vec_ref_t uv=flatcc_builder_create_type_vector(&b,data,2);
  hyperionnet_NV12Image_ref_t raw=hyperionnet_NV12Image_create(&b,img,uv,2,2,2,2);
  req=hyperionnet_Image_create(&b,hyperionnet_ImageType_as_NV12Image(raw),-1,4,60050,2,7);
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
#include "hyperhdr_request_generated.h"
int main(){
 for(const char* file: {"rgb","nv12"}) {
  uint8_t data[512]; FILE* f=fopen(file,"rb");size_t n=fread(data,1,sizeof(data),f);fclose(f);
  flatbuffers::Verifier v(data,n),u(data,n);
  assert(legacy::VerifyRequestBuffer(v)&&hyperhdrnet::VerifyRequestBuffer(u));
  auto* image=hyperhdrnet::GetRequest(data)->command_as_Image();
  assert(image->capture_restarts()==2&&image->capture_errors()==7&&image->capture_fps_milli()==60050);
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
 assert(image->capture_source()==0 && image->data_as_RawImage()->data()->Get(1)==5);
 std::cout<<"RGB & NV12 from new PicCap to both readers, legacy to new reader passed\n";
}
CPP
gcc -I"$PB/fbs" -I"$PB/fbs/native/include" send.c "$PB/fbs/native/lib/libflatccrt.a" -o send
./send > rgb; ./send nv12 > nv12
g++ -std=c++20 -I"$H/external/flatbuffers/include" -I"$H/include/flatbuffers/parser" read.cpp -o read; ./read
