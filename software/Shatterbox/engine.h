#pragma once
#include "../shared/chaos-controls.h"

// A phrase sequencer, separate from Rupture's cloud of independent grains.
namespace shatter {
class Engine {
    fb::BoundedRing history,echo;fb::Tone filter;fb::AttackSynth synth;
    fb::Random random;ghostreel::LoopSpace reverb;
    float sr=48000,side=0,phase=0,readPhase=0,oldRead=0,transition=1;
    float wet=0,mix=0,rate=1,phrase=24000,stepLength=3000,stepDuration=3000;
    float crushed=0;size_t start=0,sliceStart=0,oldStart=0,oldLength=2,captureLength=0;
    int tick=0,step=0,slices=8,crushTick=0;bool backwards=false,oldReverse=false;
    float read(size_t begin,size_t length,float position,bool reverse) const {
        return history.segment(begin,length,reverse?float(length)-position-1:position);
    }
public:
    static constexpr size_t historySamples=48000*4+16,echoSamples=48000*2+16;
    static constexpr size_t memorySamples=historySamples+echoSamples+8192;
    void init(float* memory,float sampleRate,bool=false,float channel=0) {
        sr=sampleRate;side=channel;history.init(memory,historySamples);
        echo.init(memory+historySamples,echoSamples);reverb.init(memory+historySamples+echoSamples);
    }
    float process(float x,const chaos::Parameters& p) {
        if(tick==0){
            phrase=sr*(.16f+1.84f*p.time);
            rate=std::pow(2.f,(p.pitch-.5f)*4);
        }
        tick=(tick+1)%48;
        float fuzz=std::tanh(x*(1+25*p.fuzz))*.65f;
        float source=fb::mix(x,fuzz,p.fuzz);
        float voice=synth.process(x,sr,1-p.tone,p.fuzz,p.pitch);
        source=fb::mix(p.routing==1?x:source,voice,p.synth);
        if(!p.freeze)history.push(source);
        if(captureLength==0&&history.valid>=size_t(phrase)){
            captureLength=size_t(phrase);start=(history.pos+history.size-captureLength)%history.size;
            phase=1e9f; // start a first step immediately, then keep phase bounded
        }
        float sliced=0;
        if(captureLength>0){
            if(phase>=stepDuration){
                oldStart=sliceStart;oldLength=size_t(stepLength);oldRead=readPhase;oldReverse=backwards;
                transition=0;phase=0;readPhase=0;
                if(step==0&&!p.freeze){
                    captureLength=std::min(history.valid,size_t(phrase));
                    start=(history.pos+history.size-captureLength)%history.size;
                }
                slices=2+int((1-p.grain)*14);stepLength=float(captureLength)/slices;
                stepDuration=stepLength/(p.slam?3.f:1.f);
                int chosen=step%slices;
                if(p.pattern==1&&random.next()<p.scatter)chosen=int(random.next()*slices)%slices;
                if(p.pattern==2)chosen=(step/2)%slices;
                if(side>0)chosen=(chosen+int(p.spread*(slices-1)))%slices;
                sliceStart=(start+size_t(chosen*stepLength))%history.size;
                backwards=p.direction==2||(p.direction==1&&(step%2));
                step=(step+1)%slices;
            }
            float length=stepLength;
            if(p.burst||p.pattern==2)length=std::min(length,sr*(.008f+.09f*p.stutter));
            float position=fb::wrap(readPhase,std::max(2.f,length));
            sliced=read(sliceStart,size_t(length),position,backwards);
            // Small wrap fades soften interpolation seams while preserving attacks.
            float edge=std::min(1.f,std::min(position,length-position)/std::max(1.f,sr*.001f));
            sliced*=std::max(0.f,edge);
            if(transition<1){
                float prior=read(oldStart,oldLength,oldRead,oldReverse);
                sliced=fb::mix(prior,sliced,transition);transition=std::min(1.f,transition+1/(sr*.003f));
                oldRead=fb::wrap(oldRead+rate,float(oldLength));
            }
            float octave=p.octaves?((step%2)?2.f:.5f):1.f;
            readPhase=fb::wrap(readPhase+rate*octave,std::max(2.f,length));++phase;
        }
        float delayed=echo.delay(sr*(.035f+.42f*p.time)*(1+side*p.spread*.12f));
        echo.push(sliced+std::tanh(delayed*1.3f)*std::min(.97f,p.feedback*.9f+(p.slam?.12f:0)));
        float result=sliced*.85f+delayed*p.feedback*.75f;
        if(p.routing==1)result=std::tanh(result*(1+20*p.fuzz))*.65f;
        if(p.routing==2)result=fb::mix(result,source,.3f);
        if(p.crush){if(crushTick--<=0){crushed=std::round(result*31)/31;crushTick=2+int(p.fuzz*16);}result=fb::mix(result,crushed,.8f);}
        result=filter.process(result,p.tone,sr);
        float space=reverb.process(result);
        float gate=phase<std::max(1.f,stepDuration*.65f)?1:.08f;
        result=std::tanh(result+space*p.space*1.7f*gate);
        wet+=(result-wet)*.4f;mix+=((p.on?p.mix:0)-mix)*.002f;
        if(std::fabs((p.on?p.mix:0)-mix)<.00001f)mix=p.on?p.mix:0;
        return fb::safe(fb::mix(x,wet,mix));
    }
};
}
