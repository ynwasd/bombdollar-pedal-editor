#pragma once
#include "engine.h"
#include "../shared/control-input.h"
namespace splicerelay {
struct Stomp {
 bool on=false,previous=false,before=false;float elapsed=0;
 void update(bool down,float dt){if(down&&!previous){before=on;on=!on;elapsed=0;}if(down)elapsed=std::min(1.f,elapsed+dt);if(!down&&previous&&elapsed>.5f)on=before;previous=down;}
 void release(){if(previous&&elapsed>.5f)on=before;previous=false;elapsed=0;}
};
struct Controller {
 Parameters p;Stomp foot[2];float knobs[5]={.55f,.67f,.4f,.2f,.8f},setup[3]={.5f,.5f,1},previous=0;
 int page=0;bool initialized=false,picked=true;
 float value(int i)const{return i<5?knobs[i]:setup[page];}
 void update(const fb::ControlInput&in,float dt){
  for(int i=0;i<2;i++)foot[i].update(in.down[i],dt);
  int next=std::clamp(in.toggles[2],0,2);bool changed=next!=page;
  if(changed)picked=false;page=next;
  for(int i=0;i<5;i++)knobs[i]=fb::clamp(in.knobs[i]);
  float v=fb::clamp(in.knobs[5]),target=setup[page];
  if(!initialized&&page==0)picked=true;
  if(std::fabs(v-target)<.025f||(!changed&&initialized&&(v-target)*(previous-target)<0)||in.remote[5])picked=true;
  if(picked)setup[page]=v;previous=v;initialized=true;
  p.p1=in.toggles[0]==0?fb::clamp(in.expression):knobs[0];p.p2=in.toggles[0]==2?fb::clamp(in.expression):knobs[1];
  p.loop=foot[0].on?(in.toggles[1]==0?.85f:in.toggles[1]==1?1.f:0.f):knobs[2];
  p.feedback=knobs[3];p.mix=knobs[4];p.tone=setup[0];p.level=setup[1];p.trim=setup[2];p.on=foot[1].on;
  p.program=0;for(int i=0;i<4;i++)p.program|=int(in.dips[i])<<i;
 }
 void demoDefaults(){foot[1].on=true;}
 void resetGestures(){for(auto&f:foot)f.release();foot[0].on=false;p.loop=knobs[2];}
};
}
