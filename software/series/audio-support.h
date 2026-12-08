#pragma once
#include "../shared/bounded-ring.h"
#include "../shared/chaos-controls.h"
namespace series {
// New shared utilities; approved Ghost Reel dependencies remain unchanged.
inline float sat(float x){return x/(1+std::fabs(x));}
struct Output {
 float on=0,mix=0,last=0,dx=0,dy=0;
 float process(float x,float y,const chaos::Parameters&p){
  float clean=y-dx+.995f*dy;dx=y;dy=clean;
  float a=std::fabs(clean);if(a>.65f)clean=std::copysign(.65f+.3f*(a-.65f)/(.3f+a-.65f),clean);
  last+=fb::clamp(clean-last,-.09f,.09f);on+=((p.on?1.f:0.f)-on)*.004f;mix+=(fb::clamp(p.mix)-mix)*.002f;
  return fb::safe(fb::mix(x,last,on*mix));
 }
};
// Four fixed spaced delays adapted from Phantasmagoria (FuzzyLotus, GPL-3.0).
// Provenance: ../MemoryBloom/SOURCES.md. Positive average has gain <= decay.
struct Space {
 fb::BoundedRing ring;float fb=0,lp=0;
 static constexpr size_t samples=32768;
 void init(float*m){ring.init(m,samples);}
 float process(float x,float decay,float tone,float side){
  lp+=(.025f+.65f*tone)*(x+fb*decay-lp);ring.push(lp);
  fb=(ring.delay(3984+side*103)+ring.delay(7248+side*137)+ring.delay(10896+side*173)+ring.delay(14928+side*211))*.25f;
  return fb;
 }
};
inline float drive(float x,float amount){float g=1+24*amount;return fb::mix(x,sat(x*g)*1.5f/std::sqrt(g),amount);}
}
