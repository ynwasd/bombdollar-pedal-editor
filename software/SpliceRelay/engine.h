#pragma once
#include "../shared/clean-level.h"
#include "../shared/dsp.h"
namespace splicerelay {
struct Parameters {
 float p1=.55f,p2=.67f,loop=.4f,feedback=.2f,mix=.8f,tone=.5f,level=.5f,trim=1;
 int program=1;bool on=true;
};
// Fixed storage and bounded independent read heads. No manufacturer code.
template<bool V3Routing = false> class PlaybackEngine {
 float* data=nullptr;size_t size=48000,valid=0,writer=0;int current=-1;
 struct Grain {bool active=false;float position=0,rate=1;unsigned age=0,length=1;};
 Grain grains[4];fb::Random rng;unsigned controlTick=0,spawnClock=0,randomClock=0;
 float cursor=0,head[2]={},pendulum=1,randomRate=1,grainLength=3840,rate=1,speed=0;
 float low=0,lowGain=1,highGain=1,feedbackWet=0,dcX=0,dcY=0,last=0;
 float mix=.8f,loop=.4f,gain=1,inputGain=1,feedback=0,engaged=0,fade=0;
 float goalGain=1,goalInput=1,windowTable[257]={};
 static void smooth(float& value,float target,float amount){value+=(target-value)*amount;if(std::fabs(target-value)<.0001f)value=target;}
 float window(float phase)const{float x=fb::clamp(phase)*256;unsigned i=std::min(255u,unsigned(x));return windowTable[i]+(windowTable[i+1]-windowTable[i])*(x-i);}
 static float bounded(float x){float a=std::fabs(x);return a>.7f?std::copysign(.7f+.27f*(a-.7f)/(.27f+a-.7f),x):x;}
 float wrap(float p)const{float q=fb::wrap(p,float(size));return q<float(size)?q:0;}
 static float octave(float value){const float steps[]={-2,-1,-.5f,-.25f,0,.25f,.5f,1,2};return steps[int(std::round(fb::clamp(value)*8))];}
 void clear(size_t n){size=n;valid=writer=0;cursor=head[0]=0;head[1]=float(n)*.5f;spawnClock=randomClock=0;pendulum=randomRate=1;for(auto&g:grains)g={};low=dcX=dcY=feedbackWet=0;fade=0;}
 void spawn(float position,float playbackRate,unsigned length,bool masked=false){
  if(masked)return;
  for(auto&g:grains)if(!g.active){g={true,wrap(position),playbackRate,0,std::max(32u,length)};break;}
 }
public:
 static constexpr size_t memorySamples=48000;
 void init(float* memory){data=memory;clear(memorySamples);current=-1;for(int i=0;i<=256;i++)windowTable[i]=.5f-.5f*std::cos(2*fb::pi*i/256);}
 size_t stored()const{return valid;}size_t bufferSize()const{return size;}
 float read(float p)const{
  p=wrap(p);size_t a=size_t(p),b=(a+1)%size;
  float x=a<valid?data[a]:0,y=b<valid?data[b]:0;
  return x+(y-x)*(p-a);
 }
 float process(float input,const Parameters&p){
  const int mode=std::clamp(p.program,0,15);const float a=fb::clamp(p.p1),b=fb::clamp(p.p2);
  if(controlTick==0){
   const bool variable=mode==0||mode==8||mode==9||mode==12||mode==13||mode==14;
   // Quantized milliseconds and 2 ms hysteresis reject pot jitter. Resizing is destructive.
   size_t wanted=mode==15?12000:variable?size_t(100+std::round(a*900))*48:48000;
   if(current!=mode||std::abs(int(wanted)-int(size))>=96){clear(wanted);current=mode;}
   grainLength=(mode==2||mode==3||mode==15)?480+9120*a:3840;
   if(mode==14)grainLength=960+18240*b;
   if(mode==15)grainLength=480+9120*b;
   rate=(mode==1||mode==6)?std::pow(2.f,2*a-1):1;
   lowGain=std::pow(2.f,1-2*fb::clamp(p.tone));highGain=1/lowGain;
   goalGain=p.level<.5f?2*fb::clamp(p.level):std::pow(10.f,16*(2*fb::clamp(p.level)-1)/20);
   goalInput=std::pow(10.f,(-10+10*fb::clamp(p.trim))/20);
  }controlTick=(controlTick+1)%48;
  smooth(mix,fb::clamp(p.mix),.002f);smooth(loop,fb::clamp(p.loop),.003f);
  smooth(gain,goalGain,.002f);smooth(inputGain,goalInput,.002f);
  smooth(feedback,fb::clamp(p.feedback)*.96f,.002f);
  const float dry=fb::safe(input),x=dry*inputGain;
  const float delayed=valid==size?data[writer]:0;
  // Ring regeneration (Loop) and processed feedback (FEEB) are separate paths.
  if(p.loop<.999f){
   const float retention=fb::clamp((loop-.25f)/.5f),injection=std::max(.08f,1-retention);
   data[writer]=bounded(delayed*retention+(x+feedbackWet*feedback)*injection);
   valid=std::min(size,valid+1);writer=(writer+1)%size;
  }
  float wet=0;
  if(mode==7){ // Single unrandomized slice: intentionally more abrupt than overlapping grains.
   float length=std::min(float(size),480+47520*a),start=b*(size-length);
   head[0]=fb::wrap(head[0],length);float edge=std::min(1.f,std::min(head[0],length-head[0])/24.f);
   wet=read(start+head[0])*edge;head[0]=fb::wrap(head[0]+1,length);
  }else if(mode>=8&&mode<=12){
   float rates[2]={4*b-2,0};int voices=1;
   if(mode==9)rates[0]=octave(b);
   if(mode==10){rates[0]=4*a-2;rates[1]=4*b-2;voices=2;}
   if(mode==11){rates[0]=octave(a);rates[1]=octave(b);voices=2;}
   if(mode==12){if(b>.0001f&&++randomClock>=unsigned(48000/(40*b))){randomClock=0;const float choices[]={-2,-1,-.5f,.5f,1,2};randomRate=choices[int(rng.next()*6)];}rates[0]=randomRate;}
   for(int i=0;i<voices;i++){float y=read(head[i]);if(std::fabs(rates[i])<.001f)y=0;wet+=y/voices;head[i]=wrap(head[i]+rates[i]);}
   if(mode==11)wet=std::round(wet*2048)/2048;
  }else{
   if(mode<=2)speed=2*b-1;
   if(mode==3){speed=b*pendulum;if(cursor+speed<0||cursor+speed>=size){pendulum=-pendulum;speed=-speed;}}
   if(mode==4){if(a>.0001f&&++randomClock>=unsigned(48000/(10*a))){randomClock=0;pendulum=rng.next()<.5f?-1:1;}speed=b*pendulum;}
   if(mode<=4)cursor=wrap(cursor+speed);
   if(mode==5||mode==6)cursor=b*std::max(0.f,float(size)-grainLength*rate);
   unsigned interval=unsigned(grainLength/(mode>=14?1:2));
   if(spawnClock==0){
    float position=cursor;bool masked=false;
    if(mode==5)position+=(rng.next()-.5f)*a*size*.6f;
    if(mode>=13)position=float(writer)-grainLength+(rng.next()-.5f)*size*(mode==13?b:1);
    if(mode==15)masked=rng.next()>=a;
    spawn(position,rate,unsigned(grainLength),masked);
   }spawnClock=(spawnClock+1)%std::max(16u,interval);
   for(auto&g:grains)if(g.active){
    // Half-cosine window: two overlapped voices preserve frozen musical texture.
    float phase=float(g.age)/g.length;
    wet+=read(g.position)*window(phase);g.position=wrap(g.position+g.rate);
    if(++g.age>=g.length)g.active=false;
   }
   if(mode==13)wet=fb::mix(delayed,wet,b);
  }
  // The v3 diagram puts the LOOP output gate before EQ and the FEEB return.
  const float outputGate=fb::clamp(loop*4);
  if constexpr(V3Routing) wet*=outputGate;
  low+=.0877f*(wet-low);wet=low*lowGain+(wet-low)*highGain;
  float clean=wet-dcX+.995f*dcY;dcX=wet;dcY=clean;feedbackWet=bounded(clean);
  fade=std::min(1.f,fade+1.f/240);
  clean*=V3Routing?fade:outputGate*fade;
  float target=bounded(fb::mix(x,clean*fb::cleanLevelGain(1.8f),mix)*gain);
  last+=fb::clamp(target-last,-.08f,.08f);
  smooth(engaged,p.on?1.f:0.f,.003f);
  return fb::safe(fb::mix(dry,last,engaged));
 }
};
using Engine = PlaybackEngine<>;
using V3Engine = PlaybackEngine<true>;
}
