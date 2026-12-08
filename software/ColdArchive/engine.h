#pragma once
// Cold Archive: an independent interpretation of Discomfort Designs' Iceland Spar ("loop refractor"),
// built from its public manual, panel and video captions. No original code exists to compare against.
// Shared by the browser demo and the FunBox firmware. Drift uses Valley's Dattorro tank from Valley Plateau.
#include "../shared/dsp.h"
#include "../shared/clean-level.h"
#include "../Longspan/upstream/src/Plateau/Dattorro.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace coldarchive {
constexpr float maxSeconds=60;
constexpr float fifth=1.4983071f; // 2^(7/12)
constexpr int seam=64;           // fade length at loop seams and slice edges, in samples
// Output makeup (+6 dB), applied once at the very end in float so every earlier stage keeps full resolution.
// Linear below 0.65 full-scale (shared clean-level limiter), softly bounded below 0.97: louder without clipping.
constexpr float outputGain=2.f;
enum State{Empty,Recording,Playing,Overdub,Clearing};

struct Params {
 float mix1=.75f,mix2=.75f,drift=.12f,refract=0,mode1=.55f,mode2=.3f;
 bool dry1=false,chop=false,plus=false,killDry=false,dry2=false,mono=false;
};
// Loop 1 Modes knob: ten printed positions, CCW (reverse) to CW (forward). Pairs play two heads at once.
struct Speeds{float a,b;};
constexpr Speeds loop1Modes[10]={{-2,-.5f},{-1,-fifth},{-1,-.5f},{-.5f,0},{-1,0},{1,0},{.5f,0},{1,.5f},{1,fifth},{2,.5f}};
constexpr const char* loop1Names[10]={"−2 + −½","−1 + −P5","−1 + −½","−½","−1","1","½","1 + ½","1 + P5","2 + ½"};
// Loop 2 Modes knob: 1 2 4 8 12 16 24, then R (random) and E (Euclidean).
constexpr int loop2Counts[9]={1,2,4,8,12,16,24,-1,-2};
inline int mode1Index(float v){return std::clamp(int(fb::clamp(v)*10),0,9);}
inline int mode2Index(float v){return std::clamp(int(fb::clamp(v)*9),0,8);}
inline float soft(float x){float a=std::fabs(x);return a<.8f?x:std::copysign(.8f+.2f*(a-.8f)/(.2f+a-.8f),x);}
inline uint32_t hash(uint32_t x){x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return x;}
inline bool euclid(int step,int hits,int steps){return ((step*hits)%steps)<hits;}

struct Loop {
 float* clean=nullptr;float* work=nullptr;size_t cap=0,len=0,rec=0,w=0,restore=0;State st=Empty;
 size_t ePos=0;uint32_t ePass=0;float gain=0,head[2]={0,0},headGain[2]={1,0},lastOut=0,offset=0,heal=0;bool restoring=false,jump=false;int healPhase=0;uint32_t pass=0;
 // Loop 2 sequencing and chopping
 float stepClock=0,stepLength=1,sliceStart=0,sliceLength=1,sliceUsed=0,sliceSpeed=1;int seqStep=1,count=4,euclidHits=5,gridStep=0;
 float read(const float* b,float pos)const{
  if(len<2)return 0;float v=fb::wrap(pos,float(len));if(!(v<float(len)))v=0;
  size_t i=size_t(v),j=i+1;if(j>=len)j=0;return b[i]+(b[j]-b[i])*(v-float(i));
 }
 // Playback source: the worn copy, crossfading to the clean copy while Unbend heals it.
 float sample(float pos)const{float x=read(work,pos);return heal>0?x+(read(clean,pos)-x)*heal:x;}
 float seamGain(float pos)const{float v=fb::wrap(pos,float(len));float d=std::min(v,float(len)-v);return std::min(1.f,d/seam);}
};

class Engine {
 Loop loops[2];Dattorro* verb=nullptr;double coreRate=0;float sr=48000;fb::Random rng;float lastL=0,lastR=0,mixSmooth[2]={.75f,.75f},driftSet=-1,driftGain=0;unsigned tick=0;bool lastChop=false,lastPlus=false;
 void finishRecording(Loop& l){
  l.len=std::max<size_t>(l.rec,2);l.st=Playing;l.w=0;l.ePos=0;l.ePass=0;l.head[0]=l.head[1]=0;l.pass=0;l.stepClock=0;l.sliceUsed=l.sliceLength=0;
  size_t f=std::min<size_t>(seam,l.len/4);
  for(size_t i=0;i<f;i++){float g=float(i)/float(f);l.clean[i]*=g;l.work[i]*=g;l.clean[l.len-1-i]*=g;l.work[l.len-1-i]*=g;}
 }
 // Refract: each pass of the 1x erosion head wears the working copy a little more. The clean copy is kept for Unbend.
 void erode(Loop& l,size_t i){
  float r=p.refract;if(r<=.001f||l.len<4)return;float r2=r*r;size_t prev=i?i-1:l.len-1;float& x=l.work[i];
  // Small damage per visit (so the erosion front never clicks); Refract's speed comes from visiting more often.
  x+=(l.work[prev]-x)*(.02f+.06f*r);                                  // dulling, compounding every pass
  x*=1-.003f*r;                                                       // gradual loss of level
  x+=(rng.next()-.5f)*.012f*r*std::fabs(x);                           // grit
  uint32_t seg=hash(uint32_t(i>>10)*2654435761u^(l.ePass*40503u));     // ~21 ms patches, changing each pass
  float u=float(i&1023)/1024.f,window=4*u*(1-u);window*=window; // soft edges so damage never clicks (cheap stand-in for sin²)
  if(float(seg&0xffff)/65536.f<.05f*r)x*=1-.12f*window;               // drop-outs that deepen
  if(float((seg>>16)&0xffff)/65536.f<.012f*r){size_t back=(i+l.len-std::min<size_t>(l.len-1,1+(seg%2400)))%l.len;x=fb::mix(x,l.work[back],.25f*window);} // smeared fragments
  if(!std::isfinite(x))x=0;
 }
 float playLoop1(Loop& l){
  const Speeds s=loop1Modes[mode1Index(p.mode1)];float out=0;const float sp[2]={s.a,s.b};
  // Each head fades in and out (about 5 ms) when the knob moves between single and paired positions.
  const float target[2]={s.b!=0?.62f:1.f,s.b!=0?.62f:0.f};
  for(int k=0;k<2;k++){l.headGain[k]+=(target[k]-l.headGain[k])*.004f;if(std::fabs(target[k]-l.headGain[k])<1e-6f)l.headGain[k]=target[k];float speed=sp[k]!=0?sp[k]:sp[0];
   if(k==1&&sp[1]==0&&l.headGain[1]<.0005f){l.head[1]=l.head[0];continue;}
   float pos=l.head[k];out+=l.sample(pos)*l.seamGain(pos)*l.headGain[k];l.head[k]=fb::wrap(pos+speed,float(l.len));if(!(l.head[k]<float(l.len)))l.head[k]=0;}
  return out;
 }
 int pickCount(Loop& l,int idx){int c=loop2Counts[idx];if(c==-1){constexpr int choices[6]={2,4,8,12,16,24};c=choices[std::min(5,int(rng.next()*6))];}if(c==-2)c=16;return c;}
 float playLoop2(Loop& l){
  int idx=mode2Index(p.mode2);float len=float(l.len);
  if(!p.chop){ // Seq: speed cycles 50% → 100% → 200%; Plus reverses.
   constexpr float speeds[3]={.5f,1,2};
   if(l.stepClock<=0){
    l.count=pickCount(l,idx);if(loop2Counts[idx]==-2&&l.gridStep%16==0)l.euclidHits=3+int(rng.next()*7);
    bool advance=loop2Counts[idx]!=-2||euclid(l.gridStep%16,l.euclidHits,16);if(advance)l.seqStep=(l.seqStep+1)%3;
    l.stepLength=loop2Counts[idx]==-2?len/16:len/float(l.count);l.stepClock+=std::max(32.f,l.stepLength);l.gridStep++;
   }
   l.stepClock-=1;float sp=speeds[l.seqStep]*(p.plus?-1:1),pos=l.head[0];float out=l.sample(pos)*l.seamGain(pos);
   l.head[0]=fb::wrap(pos+sp,len);if(!(l.head[0]<len))l.head[0]=0;return out;
  }
  // Chop: N sections in random order; Plus gives each section a random speed and direction.
  if(l.sliceUsed>=l.sliceLength){
   l.count=pickCount(l,idx);float start,length;
   if(loop2Counts[idx]==-2){ // Euclidean: uneven sections at the hits of E(k,16)
    if(l.gridStep%16==0)l.euclidHits=3+int(rng.next()*7);int hits[16],n=0;for(int s=0;s<16;s++)if(euclid(s,l.euclidHits,16))hits[n++]=s;
    int pick=std::min(n-1,int(rng.next()*n));int a=hits[pick],b=pick+1<n?hits[pick+1]:16;start=len*a/16;length=len*(b-a)/16;l.gridStep++;
   }else{int j=std::min(l.count-1,int(rng.next()*l.count));length=len/float(l.count);start=length*j;}
   constexpr float plusSpeeds[5]={.25f,.5f,1,2,4};
   l.sliceSpeed=p.plus?plusSpeeds[std::min(4,int(rng.next()*5))]*(rng.next()<.5f?-1:1):1;
   l.sliceStart=start;l.sliceLength=std::max(2.f*seam,length);l.sliceUsed=0;
  }
  float offset=l.sliceSpeed>0?l.sliceUsed:l.sliceLength-1-l.sliceUsed,pos=l.sliceStart+offset;
  float edge=std::min({1.f,l.sliceUsed/seam,(l.sliceLength-l.sliceUsed)/seam});
  l.sliceUsed+=std::fabs(l.sliceSpeed);return l.sample(pos)*std::max(0.f,edge);
 }
public:
 Params p;
 static size_t samplesFor(float rate){return size_t(rate*maxSeconds);}
 static size_t memorySamples(float rate){return samplesFor(rate)*4;}
 void init(float* memory,float rate=48000){
  sr=rate;size_t cap=samplesFor(rate);
  for(int k=0;k<2;k++){loops[k]=Loop{};loops[k].cap=cap;loops[k].clean=memory+cap*(2*k);loops[k].work=memory+cap*(2*k+1);loops[k].count=4;}
  double needed=std::max(48000.,double(rate));
  if(!verb||coreRate<needed){delete verb;verb=new Dattorro(needed,16,4);coreRate=needed;}
  verb->setSampleRate(rate);configureDrift();driftSet=p.drift;driftGain=.55f*std::pow(p.drift,1.5f);verb->clear();lastL=lastR=0;mixSmooth[0]=p.mix1;mixSmooth[1]=p.mix2;
 }
 // Fresh start (browser Stop / sample change): rebuild the reverb so its modulation phase restarts too.
 void restart(float* memory){Params saved=p;delete verb;verb=nullptr;coreRate=0;rng=fb::Random{};tick=0;init(memory,sr);p=saved;mixSmooth[0]=p.mix1;mixSmooth[1]=p.mix2;driftSet=p.drift;driftGain=.55f*std::pow(p.drift,1.5f);configureDrift();verb->clear();lastChop=p.chop;lastPlus=p.plus;}
 void configureDrift(){ // a slow, moving plate; equations follow Valley Plateau's parameter mapping
  // Subtle by design: on the original, Drift is a small moving space beneath the loops, not a wash (maker demos keep it low).
  verb->setTimeScale(.01+3.99*.34*.34);double d=std::min(.9999,.1+(.1+.8999*(.12+.5*p.drift)));verb->setDecay(1-(1-d)*(1-d));
  verb->setPreDelay(0);verb->setTankDiffusion(9);verb->setInputFilterLowCutoffPitch(0);verb->setInputFilterHighCutoffPitch(9.2);
  verb->setTankFilterLowCutFrequency(1.5);verb->setTankFilterHighCutFrequency(8.4);verb->setTankModSpeed(1+99*.28*.28);verb->setTankModDepth(16*.55);verb->setTankModShape(.5);verb->enableInputDiffusion(true);
 }
 const Loop& loop(int k)const{return loops[k];}
 // Footswitch actions
 void tap(int k){Loop& l=loops[k];
  switch(l.st){case Empty:case Clearing:l.st=Recording;l.rec=0;l.len=0;l.restoring=false;l.gain=1;break;
   case Recording:finishRecording(l);l.healPhase=0;l.heal=0;l.restoring=false;break;case Playing:l.st=Overdub;break;case Overdub:l.st=Playing;break;}
 }
 void clear(int k){Loop& l=loops[k];if(l.st==Recording){l.st=Empty;l.len=0;l.rec=0;return;}if(l.st!=Empty)l.st=Clearing;}
 // Unbend: fade playback over to the clean copy (50 ms), copy clean over worn in the background, then read the worn copy again.
 void unbend(){for(auto& l:loops)if(l.len>1&&l.st!=Recording&&l.healPhase!=2){l.restoring=true;l.healPhase=1;l.pass=0;}}
 void clearAll(){rng=fb::Random{};tick=0;for(auto& l:loops){l.seqStep=1;l.gridStep=0;l.stepClock=0;l.sliceUsed=l.sliceLength=0;l.headGain[0]=1;l.headGain[1]=0;l.st=Empty;l.len=l.rec=0;l.gain=0;l.restoring=false;l.healPhase=0;l.heal=0;l.offset=0;}verb->clear();lastL=lastR=0;}
 void process(float inL,float inR,float& outL,float& outR){
  (void)inR;float x=fb::safe(inL);
  if(++tick>=48){tick=0;if(std::fabs(p.drift-driftSet)>.002f){driftSet=p.drift;configureDrift();}}
  for(int k=0;k<2;k++){float t=k?p.mix2:p.mix1;mixSmooth[k]+=(t-mixSmooth[k])*.002f;if(std::fabs(t-mixSmooth[k])<1e-6f)mixSmooth[k]=t;}
  verb->process(x,0);float vl=float(verb->getLeftOutput()),vr=float(verb->getRightOutput());
  {float t=.55f*std::pow(p.drift,1.5f);driftGain+=(t-driftGain)*.002f;if(std::fabs(t-driftGain)<1e-6f)driftGain=t;} // snap: fully CCW really is off
  vl*=driftGain;vr*=driftGain;if(p.mono){float m=.5f*(vl+vr);vl=vr=m;}
  float wetIn=x+.5f*(vl+vr),loopOut=0;
  // Switching Seq/Chop or Normal/Plus moves Loop 2's reader; hand over without a click.
  if(p.chop!=lastChop||p.plus!=lastPlus){Loop& l2=loops[1];if(p.chop!=lastChop){l2.sliceUsed=l2.sliceLength;if(!p.chop)l2.head[0]=fb::wrap(l2.sliceStart+l2.sliceUsed,float(std::max<size_t>(l2.len,1)));}l2.jump=true;lastChop=p.chop;lastPlus=p.plus;}
  for(int k=0;k<2;k++){Loop& l=loops[k];float in=(k==0?p.dry1:p.dry2)?x:wetIn;
   if(l.st==Recording){l.clean[l.rec]=l.work[l.rec]=soft(in);if(++l.rec>=l.cap)finishRecording(l);continue;}
   if(l.len<2||l.st==Empty)continue;
   float y=k==0?playLoop1(l):playLoop2(l);
   if(l.jump){l.offset+=l.lastOut-y;l.jump=false;}y+=l.offset;l.offset*=.985f;if(std::fabs(l.offset)<1e-7f)l.offset=0;l.lastOut=y;
   if(l.st==Overdub){l.clean[l.w]=soft(l.clean[l.w]+in);l.work[l.w]=soft(l.work[l.w]+in);}
   // Refract's knob sets the decay speed: the erosion head visits 1 to 32 samples per output sample.
   if(l.healPhase==0&&p.refract>.001f){int steps=1+int(31*p.refract*p.refract);for(int n=0;n<steps;n++){erode(l,l.ePos);if(++l.ePos>=l.len){l.ePos=0;l.ePass++;}}}
   if(l.healPhase==1){l.heal+=1.f/2400;if(l.heal>=1){l.heal=1;l.healPhase=2;l.restore=0;}}
   if(l.healPhase==2){for(int n=0;n<64&&l.restore<l.len;n++,l.restore++)l.work[l.restore]=l.clean[l.restore];if(l.restore>=l.len){l.healPhase=0;l.heal=0;l.restoring=false;}}
   if(++l.w>=l.len){l.w=0;l.pass++;}
   float target=l.st==Clearing?0.f:1.f;l.gain+=(target-l.gain)*.004f;
   if(l.st==Clearing&&l.gain<.0005f){l.st=Empty;l.len=0;l.gain=0;continue;}
   loopOut+=y*l.gain*mixSmooth[k];
  }
  float dry=p.killDry?0.f:x;
  float L=fb::cleanLevel(dry+vl+loopOut,outputGain),R=fb::cleanLevel(dry+vr+loopOut,outputGain);
  outL=lastL=fb::safe(L);outR=lastR=fb::safe(R);
 }
 int count2()const{return loops[1].count;}
};
}
