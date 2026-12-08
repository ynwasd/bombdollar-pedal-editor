#pragma once
#include "../shared/clean-level.h"
#include "../shared/bounded-ring.h"

// Lanes: Still Current's capture engine with the octave blend replaced by musical intervals.
// Still Current itself is approved and unchanged; this is a separate effect (Steve, 2026-10-10).
namespace lanes {
struct Parameters {
    float size=.3f,mix=.5f,pitchMix=.5f,ratio=1,error=0,sustain=1,texture=.5f;
    float sensitivity=.5f,balance=.5f,duck=0;
    int errorType=0,fade=1,animate=1;
    bool glitch=true,freeze=true,halfSpeed=false;
};
struct Voice {
    fb::BoundedRing memory;
    size_t target=0, recorded=0,activeStart=0,captureStart=0,activeLength=0;
    float phase=0,octPhase=0,age=0,gain=0,rate=1,muted=1,previousOut=0,transition=0;
    bool capturing=false;
    int decimationCounter=0;
    float decimated=0;
    void trigger(size_t n) {
        target=std::max(size_t(2),std::min(memory.size/2,n));
        captureStart=activeStart==0?memory.size/2:0;
        recorded=0; capturing=true;
    }
    void record(float x) {
        if(!capturing || memory.size<4) return;
        memory.data[captureStart+recorded++]=x;
        if(recorded>=target) { capturing=false; activeStart=captureStart; activeLength=target; phase=octPhase=age=0; transition=1; }
    }
    float read(float position) const { return memory.segment(activeStart,activeLength,position); }
};
class Engine {
    float sr=48000,fast=0,slow=0,phase=0,cooldown=0;
    fb::Random random;
    fb::Envelope env;
    Voice voices[2]; // 0 glitch, 1 freeze
public:
    void init(float* glitch,float* freeze,size_t size,float rate) {
        sr=rate; voices[0].memory.init(glitch,size); voices[1].memory.init(freeze,size);
    }
    size_t captured(int v) const { return voices[v].activeLength; }
    float process(float input,const Parameters& p,bool lockGlitch=false,bool lockFreeze=false,bool manualTrigger=false,bool manual=false) {
        float level=env.process(input,sr);
        fast+=(std::fabs(input)-fast)*.01f; slow+=(std::fabs(input)-slow)*.0005f;
        cooldown=std::max(0.f,cooldown-1);
        bool onset=fast>slow*(1.3f+(1-p.sensitivity)*2) && level>.005f && cooldown==0;
        if(onset) cooldown=sr*.08f;
        bool trigger=manual?manualTrigger:(onset||manualTrigger);
        float seconds=(.02f+.98f*fb::clamp(p.size))*(p.halfSpeed?2:1);
        if(trigger) {
            if(!lockGlitch && !voices[0].capturing) voices[0].trigger(size_t(sr*seconds));
            if(!lockFreeze && !voices[1].capturing) voices[1].trigger(size_t(sr*.06f));
        }
        phase=fb::wrap(phase+1/(sr*seconds*4),1);
        float result[2]={};
        for(int v=0;v<2;++v) {
            auto& a=voices[v]; a.record(input);
            if(a.activeLength<2) continue;
            bool enabled=v==0?p.glitch:p.freeze;
            float fade=p.fade==0?.3f:(p.fade==2?.003f:.04f);
            float sustain=seconds*(.25f+8*p.sustain);
            bool locked=v==0?lockGlitch:lockFreeze;
            float desired=(enabled && (locked || p.sustain>=.995f || a.age<sr*sustain))?1:0;
            a.gain+=(desired-a.gain)*std::min(1.f,1/(sr*fade));
            float speed=a.rate;
            if(p.animate==0) speed*=1+.015f*std::sin(2*fb::pi*phase);
            float base=a.read(a.phase);
            if(p.animate==2) base=.5f*(base+a.read(a.phase+sr*.007f*std::sin(2*fb::pi*phase*.25f)));
            float shifted=a.read(a.octPhase);
            float signal=fb::mix(base,shifted,p.pitchMix);
            a.phase+=speed; a.octPhase+=speed*p.ratio;
            if(a.phase>=a.activeLength || a.phase<0) {
                a.phase=fb::wrap(a.phase,float(a.activeLength));
                a.rate=1; a.muted=1;
                if(random.next()<p.error) {
                    if(p.errorType==0) a.phase=random.next()*a.activeLength*.7f;
                    if(p.errorType==1) a.muted=random.next()<.5f?0:1;
                    if(p.errorType==2) a.rate=(random.next()<.5f?-1:1)*(.5f+random.next()*1.5f);
                }
            }
            a.octPhase=fb::wrap(a.octPhase,float(a.activeLength)); ++a.age;
            if(p.texture>.5f) signal=std::tanh(signal*(1+12*(p.texture-.5f)));
            if(p.texture<.49f) {
                int factor=1+int((.5f-p.texture)*62);
                if(++a.decimationCounter>=factor) { a.decimationCounter=0; a.decimated=signal; }
                signal=a.decimated;
            }
            signal*=a.gain*a.muted;
            if(a.transition>0) { a.transition=std::max(0.f,a.transition-1/(sr*.005f)); signal=fb::mix(signal,a.previousOut,a.transition); }
            a.previousOut=signal; result[v]=signal;
        }
        float wet=fb::mix(result[0],result[1],p.balance)/(1+8*p.duck*level);
        if(!p.glitch && !p.freeze) return input;
        return fb::safe(fb::mix(input,fb::cleanLevel(wet,1.8f),p.mix));
    }
};
}
