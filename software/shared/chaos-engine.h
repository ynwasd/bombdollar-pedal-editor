#pragma once
#include "dsp.h"
#include "bounded-ring.h"
#include "attack-synth.h"
#include "../GhostReel/loop-space.h"
namespace chaos {
struct Parameters {
    float time=.22f,feedback=.5f,grain=.25f,mix=.65f,fuzz=.35f,space=.3f;
    float pitch=.5f,scatter=.6f,stutter=.3f,tone=.75f,synth=.3f,spread=.5f;
    int direction=1,pattern=1,routing=0;
    bool on=true,freeze=false,slam=false,burst=false,crush=false,octaves=false;
};
class Engine {
    struct Grain {float start=0,phase=0,length=0,rate=1;};
    fb::BoundedRing history,echo;
    Grain grains[8];fb::Random random;
    fb::Tone tone;fb::AttackSynth synth;ghostreel::LoopSpace reverb;
    float sr=48000,clock=0,stutterPhase=0,stutterLength=0,stutterStart=0,wet=0,previous=0;
    float slowPhase=0,carrierPhase=0,crushed=0,dryWet=0,delaySamples=12000,grainSamples=2400,rate=1,density=6;
    int tick=0,slot=0,crushTick=0,repeat=0;
    bool mutant=false,wasBurst=false;float side=0;
public:
    static constexpr size_t historySamples=48000*4+16;
    static constexpr size_t memorySamples=2*historySamples+8192;
    void init(float* memory,float sampleRate,bool extreme=false,float channel=0) {
        sr=sampleRate;mutant=extreme;side=channel;
        history.init(memory,historySamples);echo.init(memory+historySamples,historySamples);
        reverb.init(memory+2*historySamples);
    }
    float process(float x,const Parameters& p) {
        if(tick==0) {
            delaySamples=sr*(.025f+1.975f*p.time)*(1+side*p.spread*.08f);
            grainSamples=sr*(.012f+.38f*p.grain);
            rate=std::pow(2.f,(p.pitch-.5f)*4);
            density=(mutant?12:5)+(mutant?55:24)*p.scatter+(p.slam?30:0);
        }
        tick=(tick+1)%48;
        float dirt=std::tanh(x*(1+22*p.fuzz))*.7f;
        float source=fb::mix(x,dirt,p.fuzz);
        float synthesized=synth.process(x,sr,1-p.tone,p.fuzz,p.pitch);
        source=fb::mix(source,synthesized,p.synth);
        float input=p.routing==1?fb::mix(x,synthesized,p.synth):source;
        if(!p.freeze)history.push(input);
        // Multiple independently windowed voices take fragments of recent input.
        clock+=density/sr;
        if(clock>=1 && history.valid>size_t(grainSamples*4+8)) {
            clock-=1;auto& g=grains[slot];slot=(slot+1)%8;g.length=grainSamples;
            float back=grainSamples*(1+random.next()*(1+8*p.scatter));
            back=std::min(back,float(history.valid)-grainSamples);
            g.start=fb::wrap(float(history.pos)-back-grainSamples,float(history.size));g.phase=0;
            bool reverse=p.direction==2||(p.direction==1&&random.next()<.65f);
            g.rate=rate*(p.octaves?(random.next()<.5f?.5f:2.f):1)*(reverse?-1:1);
            if(mutant&&p.pattern==2)g.rate*=random.next()<.5f?1.498307f:1.189207f;
        }
        float fragments=0;
        for(auto& g:grains)if(g.phase<g.length && g.length>1) {
            float phase=g.phase/g.length,window=std::sin(fb::pi*phase);window*=window;
            float read=g.rate<0?g.length-g.phase-1:g.phase;
            fragments+=history.at(g.start+read)*window*.4f;
            g.phase+=std::fabs(g.rate);
        }
        bool burst=p.burst||p.slam;
        if((burst&&!wasBurst)||(p.pattern==2&&repeat<=0)) {
            stutterLength=std::min(float(history.valid),sr*(.009f+.22f*p.stutter));
            stutterStart=fb::wrap(float(history.pos)-stutterLength,float(history.size));stutterPhase=0;repeat=int(sr*(.08f+.6f*p.time));
        }
        wasBurst=burst;if(repeat>0)--repeat;
        if(stutterLength>2 && (burst||p.pattern==2)) {
            float edge=std::min(1.f,std::min(stutterPhase,stutterLength-stutterPhase)/std::max(1.f,sr*.0015f));
            float at=p.direction==2?stutterLength-stutterPhase-1:stutterPhase;
            float chopped=history.segment(size_t(stutterStart),size_t(stutterLength),at)*edge;
            fragments=fb::mix(fragments,chopped,.9f);stutterPhase=fb::wrap(stutterPhase+rate,stutterLength);
        }
        slowPhase=fb::wrap(slowPhase+1/(sr*(.1f+2*p.time)),1);
        float motion=p.pattern==0?0:std::sin(2*fb::pi*slowPhase)*sr*.004f*p.scatter;
        float delayed=echo.delay(delaySamples+motion);
        if(mutant) {
            // Aftershock adds a second moving delay head and audio-rate
            // sidebands, then feeds that transformed signal back into the network.
            float scan=fb::wrap(slowPhase*4,1),w=std::sin(fb::pi*scan);w*=w;
            float reversed=echo.delay(delaySamples*(.3f+scan*1.4f));
            delayed=fb::mix(delayed,reversed,w*.8f);
            carrierPhase=fb::wrap(carrierPhase+.001f+.016f*p.pitch,1);
            float carrier=std::sin(2*fb::pi*carrierPhase);
            fragments=fb::mix(fragments,fragments*carrier,p.scatter*.6f);
        }
        float feedback=std::min(.985f,p.feedback*.92f+(p.slam?.18f:0));
        echo.push(input*.65f+fragments*.6f+std::tanh(delayed*(mutant?1.5f:1.f))*feedback);
        float result=delayed*.7f+fragments;
        if(p.routing==1)result=std::tanh(result*(1+18*p.fuzz))*.7f;
        if(p.routing==2)result=fb::mix(result,source,.35f);
        if(p.crush||(mutant&&p.pattern==2)) {
            if(crushTick--<=0){float steps=p.crush?31:127;crushed=std::round(result*steps)/steps;crushTick=2+int(p.fuzz*18);}
            result=fb::mix(result,crushed,p.crush?.8f:.4f);
        }
        result=tone.process(result,p.tone,sr);
        float tail=reverb.process(result);
        // Rhythmic gate keeps high SPACE settings punchy instead of a static wash.
        float gate=p.pattern==0?1:(std::sin(2*fb::pi*slowPhase*(mutant?16:8))>-.3f?1:.12f);
        result+=tail*p.space*1.8f*gate;
        result=std::tanh(result*(p.slam?1.7f:1));
        wet+=(result-wet)*.5f; // soften edges without removing deliberate chops
        dryWet+=((p.on?p.mix:0)-dryWet)*.002f;
        if(std::fabs((p.on?p.mix:0)-dryWet)<.00001f)dryWet=p.on?p.mix:0;
        previous=fb::mix(x,wet,dryWet);return fb::safe(previous);
    }
};
}
