#pragma once
#include "../shared/clean-level.h"
#include "../shared/bounded-ring.h"

namespace stillcurrent {
struct Parameters {
    float size=.3f,mix=.5f,octave=.5f,error=0,sustain=1,texture=.5f;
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
    Voice voices[2]; // 0 glitch, 1 freeze (seamless crossfaded diffused pad)
    // Tiny inline allpass diffuser (3 KB) turns Freeze into a lush, seamless ambient pad
    static constexpr int kAp1 = 223, kAp2 = 359, kAp3 = 521;
    float ap1[kAp1]{}, ap2[kAp2]{}, ap3[kAp3]{};
    int apIdx1 = 0, apIdx2 = 0, apIdx3 = 0;
    float padLp = 0.f;
    static float runAp(float* buf, int len, int& idx, float x, float g) {
        const float d = buf[idx];
        const float v = x + d * g;
        buf[idx] = v;
        if (++idx >= len) idx = 0;
        return d - v * g;
    }
    static float readCrossfaded(const Voice& a, float pos) {
        const float len = float(a.activeLength);
        const float half = len * 0.5f;
        const float pA = fb::wrap(pos, len);
        const float pB = fb::wrap(pos + half, len);
        const float uA = pA / len;
        const float uB = pB / len;
        // Parabolic triangle-sine window: 0 at loop seams, 1 at center, constant sum
        const float wA = 4.f * uA * (1.f - uA);
        const float wB = 4.f * uB * (1.f - uB);
        const float norm = 1.f / std::max(0.001f, wA + wB);
        return (a.read(pA) * wA + a.read(pB) * wB) * norm;
    }
public:
    void init(float* glitch,float* freeze,size_t size,float rate) {
        sr=rate; voices[0].memory.init(glitch,size); voices[1].memory.init(freeze,size);
        std::fill(ap1, ap1 + kAp1, 0.f);
        std::fill(ap2, ap2 + kAp2, 0.f);
        std::fill(ap3, ap3 + kAp3, 0.f);
        apIdx1 = apIdx2 = apIdx3 = 0;
        padLp = 0.f;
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
            if(!lockFreeze && !voices[1].capturing) voices[1].trigger(size_t(sr*(p.halfSpeed ? .36f : .22f)));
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
            a.gain+=(desired-a.gain)*std::min(1.f,1/(sr*(v==1 ? std::max(fade, .08f) : fade)));
            float speed=a.rate;
            if(p.animate==0) speed*=1+.015f*std::sin(2*fb::pi*phase);
            float base=(v==1) ? readCrossfaded(a, a.phase) : a.read(a.phase);
            if(p.animate==2) {
                const float choPos = a.phase+sr*.007f*std::sin(2*fb::pi*phase*.25f);
                base=.5f*(base+((v==1) ? readCrossfaded(a, choPos) : a.read(choPos)));
            }
            float octave=(v==1) ? readCrossfaded(a, a.octPhase) : a.read(a.octPhase);
            float signal=fb::mix(base,octave,std::fabs(p.octave-.5f)*2);
            a.phase+=speed; a.octPhase+=speed*(p.octave<.5f?.5f:2.f);
            if(a.phase>=a.activeLength || a.phase<0) {
                a.phase=fb::wrap(a.phase,float(a.activeLength));
                a.rate=1; a.muted=1;
                if(v==0 && random.next()<p.error) {
                    if(p.errorType==0) a.phase=random.next()*a.activeLength*.7f;
                    if(p.errorType==1) a.muted=random.next()<.5f?0:1;
                    if(p.errorType==2) a.rate=(random.next()<.5f?-1:1)*(.5f+random.next()*1.5f);
                }
            }
            a.octPhase=fb::wrap(a.octPhase,float(a.activeLength)); ++a.age;
            if(v==1) {
                // Diffuse & warm Freeze channel into a seamless ambient pad
                float d = runAp(ap1, kAp1, apIdx1, signal, 0.58f);
                d = runAp(ap2, kAp2, apIdx2, d, 0.56f);
                d = runAp(ap3, kAp3, apIdx3, d, 0.54f);
                padLp += 0.22f * (d - padLp);
                signal = padLp * 1.18f;
            }
            if(p.texture>.5f) signal=std::tanh(signal*(1+12*(p.texture-.5f)));
            if(p.texture<.49f) {
                int factor=1+int((.5f-p.texture)*62);
                if(++a.decimationCounter>=factor) { a.decimationCounter=0; a.decimated=signal; }
                signal=a.decimated;
            }
            signal*=a.gain*a.muted;
            if(a.transition>0) { a.transition=std::max(0.f,a.transition-1/(sr*(v==1 ? .04f : .005f))); signal=fb::mix(signal,a.previousOut,a.transition); }
            a.previousOut=signal; result[v]=signal;
        }
        float wet=fb::mix(result[0],result[1],p.balance)/(1+8*p.duck*level);
        if(!p.glitch && !p.freeze) return input;
        return fb::safe(fb::mix(input,fb::cleanLevel(wet,1.8f),p.mix));
    }
};
}
