#pragma once
#include "../shared/clean-level.h"
#include "../shared/chaos-controls.h"
#include "upstream/mix_matrix.h"
#include "grains.h"
namespace fracture {
// A new instrument, not an exact recreation of any linked project.
class Engine {
 fb::BoundedRing history,echo,tank[4];Cloud cloud;daisyfarm::MixMatrix<4> matrix;
 fb::Tone tone;float damp[4]={},sr=48000,side=0,wet=0,lastWet=0,hold=0,dcX=0,dcY=0,limited=0;
 float delay=12000,grain=2000,ratio=1,repeat=1500,decay=.8f,brightness=.2f;
 float mix=0,fuzz=0,space=0,feedback=0,crushMix=0;
 unsigned tick=0,crusher=0;bool wasBurst=false;
 float saturate(float x)const{return x/(1+std::fabs(x));}
 float hall(float x,bool freeze){
  float taps[4];const float times[]={1423,2081,3253,4447};
  for(int i=0;i<4;i++){float y=tank[i].delay(times[i]*(1+.04f*side));damp[i]+=brightness*(y-damp[i]);taps[i]=damp[i];}
  float out=(taps[0]+taps[1]-taps[2]+taps[3])*.5f;
  matrix.Apply(taps);
  for(int i=0;i<4;i++)tank[i].push((freeze?0:x*.32f)+taps[i]*(freeze?.9994f:decay));
  return out;
 }
public:
 static constexpr size_t historySamples=196608,tankSamples=8192;
 static constexpr size_t memorySamples=2*historySamples+4*tankSamples;
 void init(float* m,float rate,bool=false,float channel=0){
  sr=rate;side=channel;history.init(m,historySamples);echo.init(m+historySamples,historySamples);
  for(int i=0;i<4;i++)tank[i].init(m+2*historySamples+i*tankSamples,tankSamples);
  cloud.init(channel>0?0x893fd31u:0x1234abcdu);matrix.Init(sr);matrix.SetMode(daisyfarm::MixMatrix<4>::HOUSEHOLDER);
 }
 float process(float input,const chaos::Parameters& p){
  float x=fb::safe(input);
  if(tick==0){
   delay=sr*(.035f+1.7f*fb::clamp(p.time))*(1+side*p.spread*.13f);
   grain=sr*(.012f+.19f*fb::clamp(p.grain));ratio=std::pow(2.f,2*(fb::clamp(p.pitch)-.5f));
   repeat=sr*(.008f+.17f*fb::clamp(p.stutter));decay=.55f+.435f*fb::clamp(p.synth);
   brightness=.025f+.7f*fb::clamp(p.tone);
  }tick=(tick+1)%48;
  mix+=(fb::clamp(p.mix)-mix)*.002f;fuzz+=(fb::clamp(p.fuzz)-fuzz)*.002f;space+=(fb::clamp(p.space)-space)*.002f;
  feedback+=((p.slam?.93f:.88f*fb::clamp(p.feedback))-feedback)*.002f;
  crushMix+=((p.crush?1.f:0.f)-crushMix)*.003f;
  if(p.burst&&!wasBurst)cloud.anchored=false;wasBurst=p.burst;
  float feed=saturate(x+lastWet*feedback);
  float reverbed;
  if(p.routing==1){reverbed=hall(feed,p.freeze);feed=fb::mix(feed,reverbed,space);}
  else reverbed=0;
  if(!p.freeze&&!p.burst)history.push(feed);
  float fragments=cloud.process(history,sr,grain,delay,ratio,fb::clamp(p.scatter+(p.slam?.35f:0)),p.direction,p.pattern,p.octaves,p.burst,repeat);
  // Reverse-biased echo uses the grains; Forward keeps a recognisable delay tap.
  float delayed=echo.delay(delay);echo.push(feed);
  float material=p.direction==0?fb::mix(delayed,fragments,.6f):fragments;
  material=fb::mix(material,saturate(material*(1+22*fuzz))*1.4f/std::sqrt(1+22*fuzz),fuzz);
  if(++crusher>=unsigned(2+20*p.scatter)){crusher=0;hold=std::round(material*64)/64;}
  material=fb::mix(material,hold,crushMix*.8f);
  material=tone.process(material,p.tone,sr);
  if(p.routing==0){reverbed=hall(material,p.freeze);material=fb::mix(material,reverbed,space);}
  else if(p.routing==2){reverbed=hall(feed,p.freeze);material=fb::mix(material,reverbed,space);}
  // Freeze sustains the tank while the captured grains keep moving.
  float clean=material-dcX+.995f*dcY;dcX=material;dcY=clean;
  lastWet=fb::safe(clean);
  clean*=1.45f*fb::cleanLevelGain(1.9f); // output only; feedback uses lastWet above
  float magnitude=std::fabs(clean);
  if(magnitude>.65f)clean=std::copysign(.65f+.30f*(magnitude-.65f)/(.30f+magnitude-.65f),clean);
  // Bound abrupt routing/crusher changes while retaining deliberate grain gaps.
  limited+=fb::clamp(clean-limited,-.10f,.10f);
  wet+=((p.on?1.f:0.f)-wet)*.004f;
  return fb::safe(fb::mix(x,limited,mix*wet));
 }
};
}
