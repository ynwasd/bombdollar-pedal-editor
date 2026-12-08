#pragma once
#include "../shared/bounded-ring.h"
// Adapted from Farmer2K5/DaisyFarm GrainShimmer at 90c8497 (MIT declaration in
// upstream/README.md). Six overlapping windowed voices and deterministic random
// emission retained. Absolute bounded reads, reverse, frozen history, repeat
// anchors, parameter snapshots and LUT windows replace its moving-delay reader.
namespace fracture {
struct Cloud {
 struct Grain {float read=0,rate=1;int age=0,duration=0;};
 Grain voices[6];fb::Random rng;float window[257],clock=1;unsigned next=0,pulse=0;
 float anchor=0;bool anchored=false;
 void init(unsigned seed){rng.state=seed;for(auto& g:voices)g={};clock=1;next=pulse=0;anchored=false;for(int i=0;i<=256;i++)window[i]=.5f-.5f*std::cos(2*fb::pi*i/256);}
 float process(const fb::BoundedRing& h,float sr,float length,float delay,float rate,float disorder,int direction,int mode,bool octaves,bool burst,float repeat){
  float duration=burst||mode==2?repeat:length;
  duration=fb::clamp(duration,256,12000);
  const float interval=(mode==0&&!burst?duration*.48f:duration*(mode==1?1.3f:.8f));
  clock=std::min(1.f,clock+1/interval); // wait bounded for the first usable capture
  if(clock>=1&&h.valid>size_t(duration*4+8)){
   clock-=std::floor(clock);
   auto& g=voices[next];next=(next+1)%6;
   float chosenRate=rate*(octaves?(rng.next()<.5f?.5f:2):1);
   chosenRate=fb::clamp(chosenRate,.25f,4);
   bool rev=direction==2||(direction==1&&rng.next()<.5f);
   const float travel=duration*chosenRate;
   float back=fb::clamp(delay+disorder*rng.next()*sr*.6f,travel+4,float(h.valid)-4);
   if(!anchored||(!burst&&(mode!=2||pulse%4==0))){anchor=fb::wrap(float(h.pos)-back,float(h.size));anchored=true;}
   g.read=anchor+(rev?travel:0);g.rate=rev?-chosenRate:chosenRate;g.duration=int(duration);g.age=0;pulse=(pulse+1)%16;
  }
  float y=0,weight=0;
  for(auto& g:voices)if(g.age<g.duration){
   float phase=float(g.age)*256/g.duration;int i=int(phase);float w=window[i]+(window[i+1]-window[i])*(phase-i);
   y+=h.at(g.read)*w;weight+=w;
   g.read=fb::wrap(g.read+g.rate,float(h.size));++g.age;
  }
  // Unlike upstream, retain fades even with a single voice, avoiding edge spikes.
  return y/std::max(1.f,weight);
 }
};
}
