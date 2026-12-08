#pragma once
#include "../shared/bounded-ring.h"
#include "../shared/clean-level.h"
#include "controls.h"
// Dust Circuit: an independent granular delay / pitch shifter modeled on the
// documented behavior of the Red Panda Particle 2. Original code; see SOURCES.md.
namespace dustcircuit {
// Semitone sets for the pitch-step switch: octaves, octaves + fifths, semitones.
inline float snapSemitones(float semis,int steps) {
    static const float octaves[]={-12,0,12},fifths[]={-12,-5,0,7,12};
    if(steps==2)return std::round(semis);
    const float* set=steps==0?octaves:fifths;int n=steps==0?3:5;float best=set[0];
    for(int i=1;i<n;i++)if(std::fabs(set[i]-semis)<std::fabs(best-semis))best=set[i];
    return best;
}
inline float randomStep(float r,float span,int steps) { return snapSemitones((r*2-1)*span,steps); }
class Engine {
    struct Grain {float read=0,rate=1;int age=0,duration=0;};
    fb::BoundedRing history;Grain voices[8];float window[257];fb::Random rng;fb::Tone tone;fb::Envelope env;
    float sr=48000,side=0,clock=1,lfo=0,held=.5f,holdPhase=0,lastWet=0,dcX=0,dcY=0,limited=0;
    float mix=0,wet=1,fbk=0,autoLeft=0,anchor=0;unsigned next=0,tick=0;bool armed=true,anchored=false,flip=false;
    float delay=16800,length=4000,interval=4000,hz=1;
    static float saturate(float x){return x/(1+std::fabs(x));}
    static float smooth(float v,float target,float rate){v+=(target-v)*rate;return std::fabs(target-v)<1e-4f?target:v;}
    void spawn(const Parameters& p,bool frozen) {
        float mod=p.scatter?1.f:fb::clamp(p.mod),semis=p.family==0?0:snapSemitones(fb::clamp(p.pitch)*24-12,p.steps);
        float back=delay,jitter=0;
        if(p.motion==0) { // Random: positions scatter; pitch families jump between scale steps
            jitter=mod*(.5f*held+.5f*rng.next())*(p.family==2?length*2:delay*.9f);
            if(p.family>0||p.scatter)semis+=rng.next()<mod?randomStep(held,12,p.steps):0;
        } else if(p.motion==1) { // Density: regular grains, alternating detune cloud
            flip=!flip;semis+=(flip?1:-1)*mod*.3f*(side>0?1.2f:1);jitter=mod*rng.next()*length;
        } else { // LFO: sweeps read position (delay) and pitch (pitch families)
            jitter=mod*(lfo*.5f+.5f)*(p.family==2?length*2:delay*.5f);
            if(p.family>0)semis+=mod*2*lfo;
        }
        if(p.scatter)jitter+=rng.next()*delay*.8f;
        float rate=fb::clamp(std::pow(2.f,semis/12),.25f,4);
        const float travel=length*rate;
        if(p.family==2)back=8;
        bool reverse=rng.next()<(p.scatter?.5f:fb::clamp(p.reverse));
        back=fb::clamp(back+jitter,travel+8,float(history.valid)-8);
        // Held Stutter keeps re-reading one locked fragment.
        if(!(p.stutter&&anchored)){anchor=fb::wrap(float(history.pos)-back,float(history.size));anchored=p.stutter;}
        Grain& g=voices[next];next=(next+1)%8;
        g.read=anchor+(reverse?travel:0);g.rate=reverse?-rate:rate;g.duration=int(length);g.age=0;
    }
public:
    static constexpr size_t historySamples=131072,memorySamples=historySamples;
    void init(float* memory,float rate,float channel) {
        sr=rate;side=channel;history.init(memory,historySamples);rng.state=channel>0?0x5bd1e995u:0x2c1b3c6du;
        for(int i=0;i<=256;i++)window[i]=.5f-.5f*std::cos(2*fb::pi*i/256);
    }
    bool autoFrozen()const{return autoLeft>0;}
    float process(float input,const Parameters& p) {
        float x=fb::safe(input);
        if(tick==0) {
            delay=sr*.03f*std::pow(2.5f/.03f,fb::clamp(p.time))*(1+side*fb::clamp(p.spread)*.06f);
            length=fb::clamp(sr*.01f*std::pow(40.f,fb::clamp(p.grain)),256,float(sr*.4f));
            float overlap=.4f+3.6f*fb::clamp(p.density);interval=length/overlap;
            hz=.05f*std::pow(160.f,fb::clamp(p.rate));
        }
        tick=(tick+1)%48;
        lfo=std::sin(2*fb::pi*holdPhase);holdPhase+=hz/sr;
        if(holdPhase>=1){holdPhase-=1;held=rng.next();} // sample-and-hold for Random
        // Auto-freeze: a strong attack holds the history briefly (stutter), then re-arms.
        float level=env.process(x,sr,.002f,.12f),threshold=.4f*std::pow(.05f,fb::clamp(p.autofreeze));
        if(p.autofreeze>.01f&&armed&&level>threshold){autoLeft=fb::clamp(3*length,.2f*sr,1.5f*sr);armed=false;}
        if(autoLeft>0)autoLeft-=1;else if(level<threshold*.5f)armed=true;
        bool frozen=p.freeze||p.stutter||autoLeft>0;
        if(!frozen)anchored=false;
        fbk=smooth(fbk,.9f*fb::clamp(p.feedback),.002f);
        if(!frozen) {
            float tap=p.cascade?lastWet:history.delay(delay);
            float feed=saturate(tone.process(tap,.25f+.75f*fb::clamp(p.filter),sr)*fbk*1.15f)/1.15f;
            history.push(((p.spill&&!p.on)?0:x)+feed);
        }
        clock=std::min(1.f,clock+1/interval*(p.motion==1?1+fb::clamp(p.mod)*(rng.next()-.5f):1));
        if(clock>=1&&history.valid>size_t(length*4+16)){clock-=1;spawn(p,frozen);}
        float y=0,weight=0;
        for(auto& g:voices)if(g.age<g.duration) {
            float phase=float(g.age)*256/g.duration;int i=int(phase);float w=window[i]+(window[i+1]-window[i])*(phase-i);
            y+=history.at(g.read)*w;weight+=w;g.read=fb::wrap(g.read+g.rate,float(history.size));++g.age;
        }
        float grains=y/std::max(1.f,weight);
        float clean=grains-dcX+.995f*dcY;dcX=grains;dcY=clean;lastWet=fb::safe(clean);
        clean*=fb::cleanLevelGain(2.0f);
        float magnitude=std::fabs(clean);
        if(magnitude>.65f)clean=std::copysign(.65f+.30f*(magnitude-.65f)/(.30f+magnitude-.65f),clean);
        limited+=fb::clamp(clean-limited,-.10f,.10f);
        mix=smooth(mix,fb::clamp(p.mix),.002f);wet=smooth(wet,p.on?1.f:0.f,.004f);
        // Spillover (DIP 3) lets the grain tail keep sounding after bypass.
        return fb::safe(fb::mix(x,limited,mix*wet)+(p.spill?(1-wet)*mix*limited:0));
    }
};
}
