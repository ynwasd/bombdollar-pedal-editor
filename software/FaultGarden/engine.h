#pragma once
#include "../series/audio-support.h"
#include "fault-scheduler.h"
#include "word.h"
namespace fault {
class Engine {
 fb::BoundedRing history;series::Space room;series::Output output;bg::FaultEngine scheduler;
 float sr=48000,side=0,feedback=0,phase=0,anchor=0,age=0,held=0,filtered=0,span=3000,ratio=1,delay=8000;
 unsigned tick=0,clock=0;bg::FaultType previous=bg::FaultType::none;bool wasBurst=false;
 // Fixed version only (October 11, 2026; diagnosis/REPORT.md fixes 1-3).
 float slipLevel=0,clean=0,damageIn=0,damageOut=0,directLevel=0,roomLevel=0,dcIn=0,dcOut=0;
 float slipRelease=.9979f,levelSmooth=.0004f,dcPole=.9987f;
public:
 static constexpr size_t historySize=196608,memorySamples=historySize+series::Space::samples;
 // An upward bit slip is clipped at this multiple of the current playing level
 // (peak of the signal entering the slip, 10 ms release: about one cycle of
 // the guitar's lowest note, so it follows the note being played rather than
 // a loud moment just before): 1.5 = +3.5 dB. A x8 slip becomes a hard-clipped
 // crunch up to about 6-9 dB louder (RMS) than the note it hits, a x2 slip a
 // light crunch: a jump at the playing level, never a full-scale buzz from
 // hiss. (A 50 ms release let 10 ms windows reach +12 dB over the slip-free
 // render in the Bit-slips palette; 10 ms keeps every palette under +10 dB.)
 static constexpr float slipCeiling=1.5f;
 static constexpr float slipReleaseSeconds=.01f,levelSeconds=.05f,dcHz=10.f;
 // false (default): the fixed engine the pedal runs. true: the October 4
 // engine, bit for bit (browser demo comparison only).
 bool original=false;
 unsigned seen=0;
 void init(float*m,float rate,bool=false,float channel=0){sr=rate;side=channel;history.init(m,historySize);room.init(m+historySize);scheduler.reset(channel>0?0x541239u:0x71934u);
  slipRelease=std::exp(-1/(slipReleaseSeconds*rate));levelSmooth=1-std::exp(-1/(levelSeconds*rate));dcPole=1-2*fb::pi*dcHz/rate;}
 float process(float input,const chaos::Parameters&p){
  float x=fb::safe(input);
  if(tick==0){
   span=sr*(.008f+.22f*p.grain);ratio=std::pow(2.f,2*(p.pitch-.5f)+(p.octaves?1:0));delay=sr*(.025f+1.1f*p.time)*(1+side*p.spread*.09f);
   bg::FaultWeights w;
   if(p.pattern==0)w={.05f,.65f,.15f,.1f,.02f,.03f};
   else if(p.pattern==1)w={.1f,.2f,.1f,.15f,.4f,.05f};
   else w={.2f,.25f,.2f,.1f,.1f,.15f};
   scheduler.setWeights(w);scheduler.tick(sr/48,p.slam?180:4+70*p.scatter,int(8+350*p.stutter),int(delay),int64_t(history.pos));
  }tick=(tick+1)%48;
  auto event=scheduler.getCurrentFault();seen|=1u<<unsigned(event);
  float feed=series::sat(x+feedback*(p.slam?.94f:.89f*p.feedback));if(!p.freeze&&!p.burst)history.push(feed);
  if(event!=previous||(p.burst&&!wasBurst)){
   anchor=fb::wrap(float(history.pos)-delay,float(historySize));
   if(event==bg::FaultType::repeat)anchor=fb::wrap(float(scheduler.getRepeatBasePos())-span,float(historySize));
   age=0;previous=event;
  }wasBurst=p.burst;
  // Two complementary triangle heads, an independently written granular reader.
  float q=fb::wrap(phase+.5f,1),weight=1-std::fabs(2*phase-1);
  float speed=(p.direction==0?1.f:(p.direction==2?-1.f:side))*ratio;
  phase=fb::wrap(phase+((p.freeze||p.burst?0.f:1.f)-speed)/span,1);
  float y=history.delay(delay+phase*span)*weight+history.delay(delay+q*span)*(1-weight);
  if(history.valid<2)y=0;
  if(p.burst||event==bg::FaultType::repeat){float a=fb::wrap(age,span);y=history.at(anchor+(p.direction==2?span-a:a));y*=fb::clamp(std::min(a,span-a)/32);}
  else if(event==bg::FaultType::dropout)y*=.05f;
  else if(event==bg::FaultType::skip)y=history.delay(delay*.3f+span);
  else if(event==bg::FaultType::desync)y=history.delay(delay+span+float(scheduler.getDesyncOffsetBytes())*200);
  age=fb::wrap(age+ratio,span);
  if(++clock>=unsigned(1+100*p.fuzz)){clock=0;held=y;}if(event==bg::FaultType::stall)y=held;
  if(original){
   if(p.crush||event==bg::FaultType::bitslip)y=word(y,4+int((1-p.fuzz)*12),event==bg::FaultType::bitslip?scheduler.getBitSlip():0);
   y=series::drive(y,p.fuzz);filtered+=(.015f+.65f*p.tone)*(y-filtered);y=filtered;
   float r=room.process(p.routing==1?feed:y,.5f+.48f*p.synth,p.tone,side*p.spread);
   if(p.routing==2)r*=event==bg::FaultType::dropout?.1f:(event==bg::FaultType::stall?.4f:1.f);
   feedback=fb::mix(y,r,p.space*.5f);
   return output.process(x,fb::mix(y,r,p.space)*1.5f,p);
  }
  return fixedTail(x,y,feed,event,p);
 }
private:
 // Fixed version: the signal after the fault reader (y) to the output.
 float fixedTail(float x,float y,float feed,bg::FaultType event,const chaos::Parameters&p){
  const int bits=4+int((1-p.fuzz)*12);
  // 1. Bit slips follow the playing level (word.h slipWord).
  slipLevel=std::max(std::fabs(y),slipLevel*slipRelease);
  // 2. "clean": everything except the slip. The room and the feedback loop get
  //    only this, so a slip is heard once and never re-enters any memory.
  const float pre=p.crush?word(y,bits,0):y,driven=series::drive(pre,p.fuzz);
  // 3. Damage is level-matched: the drive's output is brought back to the level
  //    entering it (average level over 50 ms), never above it. Quiet signals
  //    keep unity gain (the original drive gave them up to x7.5).
  damageIn+=levelSmooth*(std::fabs(pre)-damageIn);damageOut+=levelSmooth*(std::fabs(driven)-damageOut);
  const float makeup=std::min(1.f,(damageIn+1e-9f)/(damageOut+1e-9f));
  float heard=driven;
  if(event==bg::FaultType::bitslip)heard=series::drive(slipWord(y,bits,scheduler.getBitSlip(),std::min(1.f,slipCeiling*slipLevel)),p.fuzz);
  const float tone=.015f+.65f*p.tone;
  clean+=tone*(driven*makeup-clean);filtered+=tone*(heard*makeup-filtered);
  float r=room.process(p.routing==1?feed:clean,.5f+.48f*p.synth,p.tone,side*p.spread);
  if(p.routing==2)r*=event==bg::FaultType::dropout?.1f:(event==bg::FaultType::stall?.4f:1.f);
  // 3. Gain ceiling inside the feedback loop: the room's return into the loop
  //    is held to the level of the direct signal (the room alone can ring up
  //    to ~50x at very low frequencies with Room decay high), so nothing in
  //    the loop is louder than what entered it and Feedback (<= 0.94) always
  //    decays. A 10 Hz DC remover keeps the loop from locking onto a constant.
  directLevel+=levelSmooth*(std::fabs(clean)-directLevel);roomLevel+=levelSmooth*(std::fabs(r)-roomLevel);
  const float loop=fb::mix(clean,r*std::min(1.f,(directLevel+1e-9f)/(roomLevel+1e-9f)),p.space*.5f);
  dcOut=loop-dcIn+dcPole*dcOut;dcIn=loop;feedback=dcOut;
  return output.process(x,fb::mix(filtered,r,p.space)*1.5f,p);
 }
};
}
