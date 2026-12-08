#pragma once
#include <cstdint>
#include <cstring>
#include <cstddef>
#include "fast-ring.h"
#include "fast-envelope.h"
#include "../GhostReel/controls.h"
// Optimized v3 (October 11, 2026) for the Daisy Seed 1.2. Same sound path and
// order of operations as the approved engine, per channel; v2 is kept in
// optimized-engine-v2.h. Approved sources remain unchanged.
//
// The approved pedal runs two identical engines, one per channel. Their control
// state never depends on the audio: both start equal, get the same settings and
// freeze every sample, and draw the same random sequence, so every voice
// position, fade, trigger, delay index and filter coefficient is the same in
// both. MultiEngine<N> keeps that state once and only the audio per channel.
// Each channel's arithmetic is unchanged, so N=2 output equals two N=1 engines.
//
// Other v3 changes (numerical differences are measured, see README):
//  - settings-only values are worked out when the settings change, not for
//    every voice on every sample;
//  - each voice's fade position (age/length) and the loop-voice sum's /3 use a
//    multiply plus a fused correction step on the Seed instead of a division;
//    the result is the correctly rounded quotient, the same number a division
//    gives (all floats for /3; 200 million samples for age/length, zero
//    differences). Builds without fused multiply-add simply divide;
//  - delay-memory reads add the ring length instead of a floor/divide wrap
//    (identical for every position the delay can ask for);
//  - the loop ambience uses compare-and-reset instead of integer remainder;
//  - each voice asks the memory system for its next sample one step early.
namespace guarded_detail {
using ghostreel::Parameters;

// a/b, given inverse = 1/b rounded: one multiply, then one fused correction
// (Markstein). On the Seed's FPU this replaces a 14-cycle division.
inline float quotient(float a,float b,float inverse){
#if defined(__ARM_FEATURE_FMA)
    float q=a*inverse;
    return std::fma(std::fma(-q,b,a),inverse,q);
#else
    (void)inverse;return a/b;
#endif
}
inline float third(float x){return quotient(x,3.f,1.f/3.f);}

// fb::Tone with its coefficient shared and one filter memory per channel.
struct SharedTone {
    float last=-1,lastSr=0,c=0;
    void update(float normalized,float sr){
        if(normalized!=last || sr!=lastSr) {
            last=normalized; lastSr=sr;
            float f=80.f*std::pow(200.f,fb::clamp(normalized));
            c=1.f-std::exp(-2*fb::pi*std::min(f,sr*.4f)/sr);
        }
    }
    float process(float& low,float x)const{ low+=c*(x-low); return low; }
};

template<int N> class MultiEngine {
public:
    struct Voice { size_t start=0,length=0; float phase=0,age=0,duration=0,rate=1,inverse=0,lengthF=0; };
private:
    // Shared control state.
    float sr=48000,clock=0,lfo=0; fb::Random random; Voice voices[9];
    float* history[N]={}; size_t historyRing=0,historyPos=0,historyValid=0;
    float* echo[N]={}; size_t echoRing=0,echoPos=0,echoValid=0;
    SharedTone tone,highPole,loopTone;
    size_t glitchWrite=0,glitchRead=0,glitchLength=0;
    int glitchRepeats=0,previousMode=-1;
    fb::Random glitchRandom;
    bool frozen=false;
    float releaseSamples=0;
    float* spaceMemory[N]={}; size_t spacePos[4]={};
    int crushClock=0;
    // Per-channel audio state.
    float glitchBuffer[N][4096]={};
    float toneLow[N]={},highLow[N]={},loopLow[N]={},spaceLow[N][4]={},crushed[N]={},fragmentOutput[N]={};
    // Settings-derived values, refreshed only when the Parameters change.
    Parameters cached; bool haveCached=false;
    float density=1,voiceSpeed=1,crush=0,reverb=0,levelGain=0,delayTime=0,modulationDepth=0,highFilter=0;
    float rates[9]={},weights[9]={},steps[9]={},frozenSigns[9]={};
    int live[9]={},liveCount=0;
    float lfoStep=0,releaseScale=0; size_t historyLimit=0,scanLimit=0;

    // Bit-for-bit comparison of the 14 float and 4 int settings, then the two
    // switches (padding bytes are never compared). Inline word loads: the
    // Seed's small C library copies byte by byte.
    bool changed(const Parameters& p)const{
        static_assert(offsetof(Parameters,loop)==18*4 && sizeof(float)==4 && sizeof(int)==4,"Parameters layout");
        typedef uint32_t __attribute__((may_alias)) Word;
        const Word* a=reinterpret_cast<const Word*>(&p);const Word* b=reinterpret_cast<const Word*>(&cached);
        for(int i=0;i<18;++i)if(a[i]!=b[i])return true;
        return p.loop!=cached.loop || p.delay!=cached.delay;
    }
    void refresh(const Parameters& p){
        cached=p;haveCached=true;
        density=fb::clamp(p.density,.25f,8);
        voiceSpeed=fb::clamp(p.speed,.25f,4);
        const float balance=fb::clamp(p.balance);
        liveCount=0;
        for(int i=0;i<9;++i){
            float rate=pitchRate(i,p.pitchSet);rates[i]=rate;
            weights[i]=rate<1?2*(1-balance):(rate>=2?2*balance:1);
            steps[i]=rate*voiceSpeed;
            frozenSigns[i]=(p.reverse>=0 && p.reverse>(i+.5f)/9.f)?-1.f:1.f;
            if(rate!=0)live[liveCount++]=i;
        }
        crush=fb::clamp(p.crush);reverb=fb::clamp(p.reverb);
        float level=fb::clamp(p.level);levelGain=8*level*level*level*level;
        delayTime=sr*(.001f+1.999f*p.time);
        modulationDepth=std::min(sr*.003f,delayTime*.2f);
        highFilter=std::max(0.f,p.filter-.2f);
    }
    // FastRing::delay for every channel. The read position float(pos)-samples
    // lies in (-size, size), where fb::wrap(p,size) is exactly p+size.
    void delayRead(float samples,float* value)const{
        if(echoValid<2){for(int c=0;c<N;++c)value[c]=0;return;}
        samples=fb::clamp(samples,1,float(echoRing-1));
        if(samples>echoValid){for(int c=0;c<N;++c)value[c]=0;return;}
        float p=float(echoPos)-samples;
        if(p<0)p+=float(echoRing);
        size_t a=size_t(p);float f=p-a;
        size_t next=a+1;if(next>=echoRing)next-=echoRing;
        for(int c=0;c<N;++c)value[c]=echo[c][a]+(echo[c][next]-echo[c][a])*f;
    }
    // One loop voice for one sample on every channel: FastRing::segment, then
    // the phase update. Adds segment*envelope*weight/3 to sum[c], as approved.
    inline void voiceSample(Voice& r,float rate,float step,float weight,float* sum,float envelope){
        float phase=r.phase;
        const size_t count=r.length,size=historyRing;
        if(count<=size){
            if(phase<0 || phase>=r.lengthF)phase=fb::wrap(phase,r.lengthF);
            size_t a=size_t(phase);
            size_t next=a+1;if(next>=count)next-=count;
            size_t xIndex=r.start+a;if(xIndex>=size)xIndex-=size;
            size_t yIndex=r.start+next;if(yIndex>=size)yIndex-=size;
            const float fraction=phase-a;
            for(int c=0;c<N;++c){
                float x=history[c][xIndex],y=history[c][yIndex];
                float value=x+(y-x)*fraction;
                sum[c]+=third(value*envelope*weight);
            }
        }
        float signedStep=std::copysign(rate,r.rate)*voiceSpeed;
        float nextPhase=r.phase+signedStep;
        r.phase=(nextPhase>=0 && nextPhase<r.lengthF)?nextPhase:fb::wrap(nextPhase,r.lengthF);
        r.age+=step;
        // Start fetching the next sample's memory line now (a hint; values unchanged).
        size_t ahead=r.start+size_t(std::max(r.phase,0.f));if(ahead>=size)ahead-=size;
        for(int c=0;c<N;++c)__builtin_prefetch(history[c]+ahead);
    }
    static void ringInit(float* data,size_t n){if(data)std::fill(data,data+n,0.f);}
public:
    // Every channel must use the same ring lengths.
    void init(int channel,float* h,size_t hn,float* d,size_t dn,float rate) {
        history[channel]=h;historyRing=h?hn:0;historyPos=historyValid=0;ringInit(h,historyRing);
        echo[channel]=d;echoRing=d?dn:0;echoPos=echoValid=0;ringInit(d,echoRing);
        sr=rate;lfoStep=.35f/sr;historyLimit=size_t(sr*60);scanLimit=size_t(sr*10);releaseScale=sr*1.5f;
        haveCached=false;
    }
    void initSpace(int channel,float* memory){
        spaceMemory[channel]=memory;if(memory)std::fill(memory,memory+8192,0.f);
        for(int i=0;i<4;i++){spacePos[i]=0;spaceLow[channel][i]=0;}
    }
    size_t recorded() const { return historyValid; }
    float releaseRemaining() const {return releaseSamples/sr;}
    float fragmentsOnly(int channel) const { return fragmentOutput[channel]; }
    static float pitchRate(int voice,int set){
        static constexpr float table[]={1,1,2,2,.5f,.5f,1.5f,1.5f,4};
        if(set==0 && voice!=0 && voice!=1 && voice!=4 && voice!=5)return 0;
        if(set==2){if(voice==8)return 0;if(voice==2||voice==3)return 1.189207115f;}
        return table[voice];
    }
    void process(const float* x,float* out,const Parameters& p,bool freeze) {
        if(!haveCached || changed(p))refresh(p);
        if(frozen&&!freeze)releaseSamples=releaseScale;
        if(freeze)releaseSamples=0;
        frozen=freeze;
        const bool releasing=releaseSamples>0;
        if(!frozen&&!releasing && historyRing){
            for(int c=0;c<N;++c)history[c][historyPos]=fb::safe(x[c]);
            if(++historyPos==historyRing)historyPos=0;
            historyValid=std::min(historyRing,historyValid+1);
        }
        const size_t historySize=std::min(historyValid,historyLimit);
        if((clock+=density)>=sr) {
            clock=0;
            if(!frozen && !releasing && historySize>2) for(int i=0;i<9;++i) {
                auto& r=voices[i];
                if(r.age<r.duration || random.next()>=p.chance) continue;
                r.rate=rates[i]*(random.next()<(p.reverse<0?.5f:fb::clamp(p.reverse))?-1:1);
                r.length=std::max(size_t(2),std::min(historySize,size_t(sr*(.008f+2*p.length))));
                size_t age=r.length+size_t((p.position<0?random.next():fb::clamp(p.position))*(historySize-r.length));
                r.start=historyPos+historyRing-age;
                if(r.start>=historyRing)r.start-=historyRing;
                r.phase=r.rate<0?r.length-1:0; r.age=0;
                r.duration=r.length; // age counts source samples, independent of current speed
                r.inverse=1.f/r.duration; r.lengthF=float(r.length);
            }
        }
        float fragments[N]={};
        if(frozen && historySize>2){
            // Frozen capture geometry is common to every voice for this sample.
            size_t scanSize=std::min(historySize,scanLimit);
            size_t frozenLength=std::max(size_t(2),size_t(2+(scanSize-2)*p.length));
            size_t age=frozenLength+size_t((scanSize-frozenLength)*(p.position<0?p.chance:fb::clamp(p.position)));
            size_t frozenStart=historyPos+historyRing-age;
            if(frozenStart>=historyRing)frozenStart-=historyRing;
            const float frozenLengthF=float(frozenLength);
            for(int i=0;i<9;++i){
                auto& r=voices[i];
                r.length=frozenLength;r.start=frozenStart;r.lengthF=frozenLengthF;
                // Frozen voices switch direction progressively, without random chatter.
                r.rate=rates[i]*frozenSigns[i];
            }
            for(int k=0;k<liveCount;++k){const int i=live[k];voiceSample(voices[i],rates[i],steps[i],weights[i],fragments,1);}
        } else if(releasing){
            const float t=releaseSamples/releaseScale,envelope=t*t*(3-2*t);
            for(int k=0;k<liveCount;++k){
                const int i=live[k];auto& r=voices[i];
                if(r.length<2)continue;
                voiceSample(r,rates[i],steps[i],weights[i],fragments,envelope);
            }
        } else {
            for(int k=0;k<liveCount;++k){
                const int i=live[k];auto& r=voices[i];
                if(r.age>=r.duration || r.length<2)continue;
                const float envelope=frozen?1:guarded_detail::envelope(std::min(quotient(r.age,r.duration,r.inverse),1.f));
                voiceSample(r,rates[i],steps[i],weights[i],fragments,envelope);
            }
        }
        if(releasing && --releaseSamples<=0){releaseSamples=0;for(auto& r:voices)r=Voice{};}
        // These processors touch loop voices only, before they join live guitar.
        if(crush>0){
            if(crushClock--<=0){float levels=std::pow(2.f,16-13*crush);for(int c=0;c<N;++c)crushed[c]=std::round(fragments[c]*levels)/levels;crushClock=int(crush*31);}
            for(int c=0;c<N;++c)fragments[c]=fragments[c]+(crushed[c]-fragments[c])*crush;
        }else crushClock=0;
        loopTone.update(p.loopFilter,sr);
        const bool soften=p.loopFilter<.999f;
        for(int c=0;c<N;++c){float softened=loopTone.process(loopLow[c],fragments[c]);if(soften)fragments[c]=softened;}
        if(spaceMemory[0]){
            // Loop ambience: ghostreel::LoopSpace's arithmetic, positions shared.
            static constexpr size_t lengths[4]={1493,1601,1867,1999};
            for(int c=0;c<N;++c){
                float* memory=spaceMemory[c];float* low=spaceLow[c];
                float v[4],sum=0;
                for(int i=0;i<4;i++){v[i]=memory[i*2048+spacePos[i]];low[i]+=.25f*(v[i]-low[i]);sum+=low[i];}
                for(int i=0;i<4;i++)memory[i*2048+spacePos[i]]=fb::safe(fragments[c]*.3f+.86f*(sum*.5f-low[i]));
                float ambience=(v[0]+v[1]-v[2]-v[3])*.5f;
                fragments[c]+=ambience*reverb*1.5f;
            }
            for(int i=0;i<4;i++)if(++spacePos[i]==lengths[i])spacePos[i]=0;
        }
        float source[N];
        for(int c=0;c<N;++c){fragmentOutput[c]=p.loop?fragments[c]*levelGain:0;source[c]=x[c]+fragmentOutput[c];}
        lfo+=lfoStep;if(lfo>=1)lfo-=1;
        float delayed[N];delayRead(delayTime,delayed);
        if(p.mode==0) {
            // Stable echo plus two gently detuned voices: chorus thickness
            // without swinging the entire echo through a deep pitch wobble.
            float modulation=std::sin(2*fb::pi*lfo)*modulationDepth,plus[N],minus[N];
            delayRead(delayTime+modulation,plus);delayRead(delayTime-modulation,minus);
            for(int c=0;c<N;++c)delayed[c]=.4f*delayed[c]+.3f*plus[c]+.3f*minus[c];
        }
        if(p.mode!=previousMode) { glitchWrite=glitchRead=glitchLength=0;glitchRepeats=0;previousMode=p.mode; }
        if(p.mode==2) {
            // Capture the echo itself, then replay short slices at original speed.
            if(!glitchRepeats) {
                if(!glitchWrite)glitchLength=std::min(size_t(4096),std::max(size_t(2),size_t(sr*(.02f+.06f*fb::clamp(p.time)))));
                for(int c=0;c<N;++c)glitchBuffer[c][glitchWrite]=delayed[c];
                if(++glitchWrite>=glitchLength) { glitchWrite=0;glitchRead=0;glitchRepeats=2+int(glitchRandom.next()*4); }
            } else {
                float edge=std::min(1.f,std::min(float(glitchRead),float(glitchLength-1-glitchRead))/std::max(1.f,sr*.002f));
                for(int c=0;c<N;++c)delayed[c]=fb::mix(delayed[c],glitchBuffer[c][glitchRead],edge);
                if(++glitchRead>=glitchLength){glitchRead=0;--glitchRepeats;}
            }
        }
        tone.update(p.filter,sr);highPole.update(highFilter,sr);
        for(int c=0;c<N;++c){
            float low=tone.process(toneLow[c],delayed[c]);
            float band=low-highPole.process(highLow[c],low);
            float filtered=p.filterMode==0?band:(p.filterMode==2?delayed[c]-low:low);
            if(echoRing)echo[c][echoPos]=fb::safe(source[c]+filtered*p.regen*.97f);
            out[c]=fb::safe(source[c]+(p.delay?filtered*.65f:0));
        }
        if(echoRing){if(++echoPos==echoRing)echoPos=0;echoValid=std::min(echoRing,echoValid+1);}
    }
};
}
