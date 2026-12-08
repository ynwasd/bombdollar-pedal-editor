#pragma once
#include <algorithm>
#include <cmath>
#include "upstream/src/Plateau/Dattorro.hpp"
#include "upstream/src/dsp/shaping/NonLinear.hpp"
#include "factory.h"
namespace port {
struct Engine {
 Dattorro* core=nullptr;float dry=1,wet=.5,sensitivity=1;bool soft=false;
 void init(){if(!core){core=new Dattorro(48000,16,4);core->setSampleRate(48000);}reset();}
 void reset(){if(core){core->freeze(false);core->clear();}}
 void configure(const float* p,bool killDry,bool alternate){
  dry=killDry?0:p[0];wet=p[1];
  float size=p[13]>.5?std::clamp(.0025f*std::pow(2.f,p[2]*5),.0025f,2.5f):.01f+3.99f*p[2]*p[2];
  float decay=std::min(.9999f,.1f+(.1f+.8999f*p[3]));decay=1-(1-decay)*(1-decay);
  core->setTimeScale(size);core->setDecay(decay);core->setPreDelay(.5*p[4]);core->setTankDiffusion(10*p[5]);
  core->setInputFilterLowCutoffPitch(10-std::min(10.f,10*p[6]+5));core->setInputFilterHighCutoffPitch(std::min(10.f,10*p[7]+5));
  core->setTankFilterLowCutFrequency(10-std::min(10.f,10*p[8]+5));core->setTankFilterHighCutFrequency(std::min(10.f,10*p[9]+5));
  core->setTankModSpeed(1+99*p[10]*p[10]);core->setTankModDepth(16*p[11]);core->setTankModShape(.001+.998*p[12]);
  core->enableInputDiffusion(p[14]>.5);sensitivity=p[15]>.5?.12589254f:1;soft=p[16]>.5;core->freeze(alternate||p[17]>.5);
 }
 void process(const float* l,const float* r,float* ol,float* oright){for(int i=0;i<48;++i){float a=std::clamp(l[i],-1.f,1.f),b=std::clamp(r[i],-1.f,1.f);core->process(a*sensitivity,b*sensitivity);float x=a*dry+core->getLeftOutput()*wet,y=b*dry+core->getRightOutput()*wet;ol[i]=soft?tanhDriveSignal(x*1.11f,.95f)*.9999f:std::clamp(x,-1.f,1.f);oright[i]=soft?tanhDriveSignal(y*1.11f,.95f)*.9999f:std::clamp(y,-1.f,1.f);}}
};
}
