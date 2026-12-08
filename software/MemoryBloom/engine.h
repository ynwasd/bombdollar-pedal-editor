#pragma once
#include "../shared/clean-level.h"
#include "../series/audio-support.h"
// Adapted from FuzzyLotus/Phantasmagoria v31b, GPL-3.0. See SOURCES.md.
namespace bloom {
// Upstream GrainReader's complementary triangle windows, with rate-controlled
// delay sweep and explicit bounded reads. Window resets happen at zero weight.
struct ReversePair {
 float phase=0;
 float read(const fb::BoundedRing& b,float span,float ratio,float base,bool frozen){
  float a=phase,q=fb::wrap(a+.5f,1.f),wa=1-std::fabs(2*a-1),wb=1-std::fabs(2*q-1);
  phase=fb::wrap(phase+(ratio+(frozen?0.f:1.f))/span,1.f);
  return (b.delay(base+a*span)*wa+b.delay(base+q*span)*wb)/std::max(.001f,wa+wb);
 }
};
class Engine {
 fb::BoundedRing delay,freeze[3];ReversePair reverse;series::Space room;series::Output output;
 float sr=48000,side=0,fb=0,erosion=0,ph=0,age=0,hold=0,freezeGain=0,delayS=10000,ratio=1,span=10000;
 float fz[3]={};unsigned tick=0,clock=0;
public:
 static constexpr size_t history=196608,memorySamples=history+3*16384+series::Space::samples;
 void init(float*m,float rate,bool=false,float channel=0){sr=rate;side=channel;delay.init(m,history);for(int i=0;i<3;i++)freeze[i].init(m+history+i*16384,16384);room.init(m+history+3*16384);}
 float process(float input,const chaos::Parameters&p){
  float x=fb::safe(input);
  if(tick==0){delayS=sr*(.025f+1.6f*p.time)*(1+side*p.spread*.08f);span=sr*(.035f+.6f*p.grain);ratio=std::pow(2.f,2*(p.pitch-.5f)+(p.octaves?1:0));}tick=(tick+1)%48;
  ph=fb::wrap(ph+( .1f+4*p.stutter)/sr,1.f);float mod=std::sin(ph*2*fb::pi)*p.scatter*sr*.006f;
  float feed=series::sat(x+fb*(p.slam?.95f:.92f*p.feedback));
  if(!p.freeze&&!p.burst)delay.push(feed);
  float base=std::max(2.f,delayS-span*.5f),rev=reverse.read(delay,span,ratio,base,p.freeze||p.burst);
  float forward=delay.delay(delayS+mod);
  float y=p.direction==0?forward:(p.direction==1?fb::mix(forward,rev,.5f):rev);
  // v31b's extra +500/+1200 sample taps, scaled and controlled here.
  float smear=p.pattern==0?0.f:(p.pattern==1?.45f:.9f);smear*=.25f+.75f*p.feedback;
  y=y*(1-smear*.45f)+delay.delay(delayS+500+mod)*smear*.28f+delay.delay(delayS+1200-mod)*smear*.22f;
  erosion+=(.018f+.65f*p.tone)*(y-erosion);y=erosion;fb=y;
  // Three continuously primed freeze loops, adapted from FreezeVoice. Smooth
  // capture/read gates and lossy feedback avoid indefinitely accumulating DC.
  freezeGain+=((p.freeze?1.f:0.f)-freezeGain)*.001f;
  float frozen=0;const float times[]={4656,7152,9552};
  for(int i=0;i<3;i++){freeze[i].push(x*(1-freezeGain)+fz[i]*freezeGain*.999f);fz[i]=freeze[i].delay(times[i]+mod*.05f);frozen+=fz[i]*freezeGain*.25f;}
  if(p.burst){age=fb::wrap(age+1,sr*(.009f+.15f*p.stutter));y=delay.delay(base+age)*(.6f+.4f*std::sin(age/sr*100));}else age=0;
  y=series::drive(y+frozen,p.fuzz);
  if(++clock>=unsigned(2+30*p.scatter)){clock=0;hold=std::round(y*128)/128;}if(p.crush)y=fb::mix(y,hold,.8f);
  float r=room.process(p.routing==1?feed:y,.5f+.48f*p.synth,p.tone,side*p.spread);
  if(p.routing==2)y=fb::mix(y,r,.35f+.6f*p.space)*(.6f+.4f*std::fabs(std::sin(ph*2*fb::pi)));
  else y=fb::mix(y,r,p.space);
  return output.process(x,y*1.5f*fb::cleanLevelGain(2.0f),p);
 }
};
}
