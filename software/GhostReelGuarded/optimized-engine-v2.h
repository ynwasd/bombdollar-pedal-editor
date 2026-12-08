#pragma once
#include "fast-ring.h"
#include "fast-envelope.h"
#include "../GhostReel/controls.h"
// Optimized v2 (October 8-9, 2026), kept unchanged for comparison and recovery.
// v3 lives in optimized-engine.h. Approved sources remain unchanged.
namespace guarded_v2_detail {
using guarded_detail::FastRing;
using ghostreel::Parameters;
using ghostreel::Reader;
using ghostreel::LoopSpace;
class Engine {
    FastRing history,echo; fb::Random random; fb::Tone tone,highPole;
    Reader readers[9]; float sr=48000,clock=0,lfo=0;
    float glitchBuffer[4096]={};
    size_t glitchWrite=0,glitchRead=0,glitchLength=0;
    int glitchRepeats=0,previousMode=-1;
    fb::Random glitchRandom;
    bool frozen=false;
    float releaseSamples=0;
    LoopSpace space;fb::Tone loopTone;
    float crushed=0;int crushClock=0;
    float fragmentOutput=0;
public:
    void init(float* h,size_t hn,float* d,size_t dn,float rate) { history.init(h,hn); echo.init(d,dn); sr=rate; }
    void clear() { history.clear(); echo.clear(); space.clear();for(auto& r:readers) r=Reader{}; glitchWrite=glitchRead=glitchLength=0;glitchRepeats=0;releaseSamples=0;frozen=false;fragmentOutput=0;crushClock=0;crushed=0;loopTone=fb::Tone{}; }
    size_t recorded() const { return history.valid; }
    void initSpace(float* memory){space.init(memory);}
    float releaseRemaining() const {return releaseSamples/sr;}
    static float pitchRate(int voice,int set){
        const float rates[]={1,1,2,2,.5f,.5f,1.5f,1.5f,4};
        if(set==0 && voice!=0 && voice!=1 && voice!=4 && voice!=5)return 0;
        if(set==2){if(voice==8)return 0;if(voice==2||voice==3)return 1.189207115f;}
        return rates[voice];
    }
    float fragmentsOnly() const { return fragmentOutput; }
    float process(float x,const Parameters& p,bool freeze) {
        if(frozen&&!freeze)releaseSamples=sr*1.5f;
        if(freeze)releaseSamples=0;
        frozen=freeze;
        bool releasing=releaseSamples>0;
        if(!frozen&&!releasing) history.push(x);
        size_t historySize=std::min(history.valid,size_t(sr*60));
        if((clock+=fb::clamp(p.density,.25f,8))>=sr) {
            clock=0;
            if(!frozen && !releasing && historySize>2) for(int i=0;i<9;++i) {
                auto& r=readers[i];
                if(r.age<r.duration || random.next()>=p.chance) continue;
                r.rate=pitchRate(i,p.pitchSet)*(random.next()<(p.reverse<0?.5f:fb::clamp(p.reverse))?-1:1);
                r.length=std::max(size_t(2),std::min(historySize,size_t(sr*(.008f+2*p.length))));
                size_t age=r.length+size_t((p.position<0?random.next():fb::clamp(p.position))*(historySize-r.length));
                r.start=history.pos+history.size-age;
                if(r.start>=history.size)r.start-=history.size;
                r.phase=r.rate<0?r.length-1:0; r.age=0;
                r.duration=r.length; // age counts source samples, independent of current speed
            }
        }
        float fragments=0;
        // Frozen capture geometry is common to every voice for this sample.
        size_t frozenLength=0,frozenStart=0;
        if(frozen && historySize>2){
            size_t scanSize=std::min(historySize,size_t(sr*10));
            frozenLength=std::max(size_t(2),size_t(2+(scanSize-2)*p.length));
            size_t age=frozenLength+size_t((scanSize-frozenLength)*(p.position<0?p.chance:fb::clamp(p.position)));
            frozenStart=history.pos+history.size-age;
            if(frozenStart>=history.size)frozenStart-=history.size;
        }
        const float voiceSpeed=fb::clamp(p.speed,.25f,4);
        const float voiceBalance=fb::clamp(p.balance);
        for(int i=0;i<9;++i) {
            auto& r=readers[i];
            if(frozen && historySize>2) {
                r.length=frozenLength;r.start=frozenStart;
                // Frozen voices switch direction progressively, without random chatter.
                r.rate=pitchRate(i,p.pitchSet)*((p.reverse>=0 && p.reverse>(i+.5f)/9.f)?-1:1);
            } else if(!releasing && r.age>=r.duration) continue;
            if(r.length<2) continue;
            float rate=pitchRate(i,p.pitchSet);
            if(rate==0)continue;
            r.rate=std::copysign(rate,r.rate);
            float envelope=(frozen||releasing)?1:guarded_detail::envelope(fb::clamp(r.age/r.duration));
            if(releasing){float t=releaseSamples/(sr*1.5f);envelope*=t*t*(3-2*t);}
            float weight=rate<1?2*(1-voiceBalance):(rate>=2?2*voiceBalance:1);
            // Fixed equal-power scaling for nine voices. Dividing by nine
            // made sparse fragments disappear beneath the live guitar.
            fragments+=history.segment(r.start,r.length,r.phase)*envelope*weight/3;
            float step=r.rate*voiceSpeed;
            float nextPhase=r.phase+step;
            r.phase=(nextPhase>=0 && nextPhase<float(r.length))?nextPhase:fb::wrap(nextPhase,float(r.length));
            r.age+=std::fabs(step);
        }
        if(releasing && --releaseSamples<=0){releaseSamples=0;for(auto& r:readers)r=Reader{};}
        // These processors touch loop voices only, before they join live guitar.
        float crush=fb::clamp(p.crush);
        if(crush>0){
            if(crushClock--<=0){float steps=std::pow(2.f,16-13*crush);crushed=std::round(fragments*steps)/steps;crushClock=int(crush*31);}
            fragments=fb::mix(fragments,crushed,crush);
        }else crushClock=0;
        float softened=loopTone.process(fragments,p.loopFilter,sr);
        if(p.loopFilter<.999f)fragments=softened;
        float ambience=space.process(fragments);
        fragments+=ambience*fb::clamp(p.reverb)*1.5f;
        // Original's loop level is independent of the always-present live signal.
        // Middle-ground auditioning range: 2x the earlier quiet maximum.
        // Fourth-power taper keeps quieter settings accessible. High settings
        // intentionally can drive the existing output/feedback safety clamps.
        float level=fb::clamp(p.level);
        fragmentOutput=p.loop?fragments*(8*level*level*level*level):0;
        float source=x+fragmentOutput;
        float time=sr*(.001f+1.999f*p.time);
        lfo=fb::wrap(lfo+.35f/sr,1);
        float delayed=echo.delay(time);
        if(p.mode==0) {
            // Stable echo plus two gently detuned voices: chorus thickness
            // without swinging the entire echo through a deep pitch wobble.
            float modulation=std::sin(2*fb::pi*lfo)*std::min(sr*.003f,time*.2f);
            delayed=.4f*delayed+.3f*echo.delay(time+modulation)+.3f*echo.delay(time-modulation);
        }
        if(p.mode!=previousMode) { glitchWrite=glitchRead=glitchLength=0;glitchRepeats=0;previousMode=p.mode; }
        if(p.mode==2) {
            // Capture the echo itself, then replay short slices at original speed.
            // This is rhythmic stutter, not the previous pitched-delay algorithm.
            if(!glitchRepeats) {
                if(!glitchWrite)glitchLength=std::min(size_t(4096),std::max(size_t(2),size_t(sr*(.02f+.06f*fb::clamp(p.time)))));
                glitchBuffer[glitchWrite++]=delayed;
                if(glitchWrite>=glitchLength) { glitchWrite=0;glitchRead=0;glitchRepeats=2+int(glitchRandom.next()*4); }
            } else {
                float edge=std::min(1.f,std::min(float(glitchRead),float(glitchLength-1-glitchRead))/std::max(1.f,sr*.002f));
                delayed=fb::mix(delayed,glitchBuffer[glitchRead],edge);
                if(++glitchRead>=glitchLength){glitchRead=0;--glitchRepeats;}
            }
        }
        float low=tone.process(delayed,p.filter,sr);
        float band=low-highPole.process(low,std::max(0.f,p.filter-.2f),sr);
        float filtered=p.filterMode==0?band:(p.filterMode==2?delayed-low:low);
        echo.push(source+filtered*p.regen*.97f);
        return fb::safe(source+(p.delay?filtered*.65f:0));
    }
};
}
