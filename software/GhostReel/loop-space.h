#pragma once
#include "../shared/dsp.h"
namespace ghostreel {
// Four damped, cross-fed delay lines. Storage supplied outside Engine so
// the pedal can place it in SDRAM rather than its limited internal flash.
struct LoopSpace {
 float* memory=nullptr; size_t pos[4]={};float low[4]={};
 void init(float* data){memory=data;clear();}
 void clear(){if(memory)std::fill(memory,memory+8192,0.f);for(int i=0;i<4;i++){pos[i]=0;low[i]=0;}}
 float process(float x){
  if(!memory)return 0;
  const size_t lengths[]={1493,1601,1867,1999};float v[4],sum=0;
  for(int i=0;i<4;i++){v[i]=memory[i*2048+pos[i]];low[i]+=.25f*(v[i]-low[i]);sum+=low[i];}
  for(int i=0;i<4;i++){memory[i*2048+pos[i]]=fb::safe(x*.3f+.86f*(sum*.5f-low[i]));pos[i]=(pos[i]+1)%lengths[i];}
  return (v[0]+v[1]-v[2]-v[3])*.5f;
 }
};
}
