#pragma once
#include "engine.h"
namespace ghostreel {
// Physical order and expression mapping shared by firmware and browser.
inline void controls(Parameters& p,const float* k,bool enabled,bool dip3,bool dip4,float expression,bool dip2=false) {
 p.time=fb::clamp(k[0]);p.regen=fb::clamp(k[1]);p.filter=fb::clamp(k[2]);
 p.length=fb::clamp(k[3]);p.chance=fb::clamp(k[4]);p.level=fb::clamp(k[5]);
 p.speed=1;p.density=1;p.position=-1;p.reverse=-1;p.balance=.5f;p.reverb=0;p.loopFilter=1;p.crush=0;
 if(!enabled)return;
 float e=fb::clamp(expression);
 if(dip2){
  if(dip3&&dip4)p.crush=e;
  else if(dip3)p.reverb=e;
  else if(dip4)p.loopFilter=e;
  else p.balance=e;
  return;
 }
 if(dip3&&dip4)p.reverse=e;
 else if(dip3)p.density=.25f*std::pow(32.f,e);
 else if(dip4)p.position=e;
 else p.speed=std::pow(4.f,2*e-1); // quarter to quadruple speed; midpoint unity
}
}
