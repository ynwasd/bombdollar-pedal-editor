#pragma once
#include <cstring>
#include "../shared/fast-math.h"
#include "controls.h"
// Soft Recall: an independent micro-loop and reverb modeled on the signal path printed
// in the NativeAudio Sweet Pine manual. Original code; see SOURCES.md.
//
// Path: Memory (always listening) -> one Micro-Loop voice -> Sustain delay ->
//       recirculating Predelay -> Reverb -> equal-power mix.
namespace softrecall {
struct Line {
    float* data=nullptr;int size=0,pos=0;
    float* init(float* p,int n){data=p;size=n;pos=0;return p+n;}
    void clear(){std::memset(data,0,sizeof(float)*size);pos=0;}
    void push(float x){data[pos]=x;pos=pos+1==size?0:pos+1;}
    float read(float delay)const {
        delay=fb::clamp(delay,1,float(size-2));
        float p=float(pos)-delay;if(p<0)p+=float(size);
        int a=int(p);float f=p-a;int b=a+1==size?0:a+1;
        return data[a]+(data[b]-data[a])*f;
    }
};
struct OnePole {
    float y=0;
    float low(float x,float c){y+=c*(x-y);return y;}
    float high(float x,float c){y+=c*(x-y);return x-y;}
};
inline float coefficient(float hz,float sr){return fb::fastOnePoleHz(std::min(hz,sr*.45f),sr);}
inline float softLimit(float x){float a=std::fabs(x);return a<=.7f?x:std::copysign(.7f+.28f*(a-.7f)/(.28f+a-.7f),x);}
// Eight delay lines through a Householder mix: small, dense, and cheap on the Seed.
class Reverb {
public:
    static constexpr int lines=8,lineSize=30000,diffuseSize=1500,memorySize=lines*lineSize+4*diffuseSize;
    float* init(float* p,float sampleRate) {
        sr=sampleRate;for(auto& l:line)p=l.init(p,lineSize);for(auto& d:diffuse)p=d.init(p,diffuseSize);reset();return p;
    }
    void reset() {
        for(auto& l:line)l.clear();
        for(auto& d:diffuse)d.clear();
        for(auto& f:damp)f=OnePole{};
        for(int i=0;i<lines;i++){phase[i]=float(i)/lines;cachedGain[i]=0.5f;cachedLen[i]=1447.f;}
        size=-1;ctrlTick=0;cachedDampC=0.3f;cachedTargetSize=0.5f;cachedSeconds=1.f;
    }
    void process(float inL,float inR,float dream,float tone,float& outL,float& outR) {
        static const float base[lines]={1447,1693,1973,2281,2633,3011,3469,3923};
        const bool ctrl=((ctrlTick++&15)==0);
        if(ctrl) {
            dream=fb::clamp(dream);
            const float d13=dream>1e-5f?fb::fastPow2(1.3f*fb::fastLog2(dream)):0.f;
            const float d16=dream>1e-5f?fb::fastPow2(1.6f*fb::fastLog2(dream)):0.f;
            cachedTargetSize=.22f+1.25f*d13;
            cachedSeconds=.25f*fb::fastPow2(8.129283f*d16); // 280^d16 = 2^(log2(280)*d16)
            if(size<0)size=cachedTargetSize;
            size+=(cachedTargetSize-size)*(.00006f*16.f);
            const float drift=dream>.5f?(dream-.5f)*2:0;
            const float hz=.09f;
            const float depth=drift*.0087f*sr/(2*fb::pi*hz);
            cachedDampC=coefficient(2200+15000*fb::clamp(tone)*(1-.55f*dream),sr);
            const float decayScale=-3.f*3.321928f/(sr*cachedSeconds);
            for(int i=0;i<lines;i++) {
                phase[i]+=(hz*(1+.13f*i)*16.f)/sr;if(phase[i]>=1)phase[i]-=1;
                const float tri=4*std::fabs(phase[i]-.5f)-1;
                cachedLen[i]=base[i]*size+depth*(1+tri);
                cachedGain[i]=std::min(.9996f,fb::fastPow2(decayScale*cachedLen[i]));
            }
        }
        float sum=0,read[lines];
        for(int i=0;i<lines;i++) {
            read[i]=damp[i].low(line[i].read(cachedLen[i]),cachedDampC)*cachedGain[i];
            sum+=read[i];
        }
        sum*=2.f/lines;
        float a=allpass(0,allpass(1,inL,.6f),.6f),b=allpass(2,allpass(3,inR,.6f),.6f);
        for(int i=0;i<lines;i++) {
            float in=(i&1?b:a)*.5f;
            line[i].push(softLimit(read[i]-sum+in));
        }
        outL=read[0]+read[2]+read[4]-read[6];outR=read[1]+read[3]-read[5]+read[7];
        outL*=.4f;outR*=.4f;
    }
private:
    float allpass(int i,float x,float g) {
        static const float length[4]={223,359,271,431};
        float d=diffuse[i].read(length[i]),v=x+d*g;diffuse[i].push(v);return d-v*g;
    }
    Line line[lines],diffuse[4];OnePole damp[lines];
    float sr=48000,size=-1,phase[lines]={},cachedLen[lines]={},cachedGain[lines]={};
    float cachedDampC=0.3f,cachedTargetSize=0.5f,cachedSeconds=1.f;
    int ctrlTick=0;
};
class Engine {
public:
    static constexpr int memorySeconds=2,sustainSize=26000,predelaySize=4400;
    static constexpr int workspace=48000*memorySeconds+sustainSize*2+predelaySize*2+Reverb::memorySize;
    void init(float* p,float sampleRate) {
        sr=sampleRate;recordSize=int(sr)*memorySeconds;record=p;p+=recordSize;
        p=echo[0].init(p,sustainSize);p=echo[1].init(p,sustainSize);
        p=pre[0].init(p,predelaySize);p=pre[1].init(p,predelaySize);
        p=reverb.init(p,sr);reset();
    }
    void reset() {
        std::memset(record,0,sizeof(float)*recordSize);
        for(auto& e:echo)e.clear();
        for(auto& q:pre)q.clear();
        reverb.reset();writeAt=0;sealed=false;regionStart=0;regionLength=0;memoryLevel=0;refractory=0;fast=slow=0;
        voice[0]=voice[1]=Voice{};active=0;gap=0;lastHold=false;wobblePhase=0;reverbGate=0;loopGate=0;keepNow=1;
        for(auto& f:lowCutL)f=OnePole{};
        for(auto& f:lowCutR)f=OnePole{};
        rng=fb::Random{};dreamNow=-1;
    }
    bool holding()const{return lastHold;}
    float memoryMs()const{return regionLength*1000/sr;}
    void process(float inL,float inR,const Parameters& p,float& outL,float& outR) {
        float dry=p.mono?inL:(inL+inR)*.5f;
        listen(dry,p);
        float loopL=0,loopR=0;
        loopGate=glide(loopGate,p.loop||p.trails?1.f:0.f,.003f);
        reverbGate=glide(reverbGate,p.reverb?1.f:0.f,.004f);
        if(!p.loop&&!p.reverb&&!p.trails&&loopGate==0&&reverbGate==0){outL=inL;outR=p.mono?inL:inR;return;}
        playVoice(p,loopL,loopR);
        float cut=coefficient(40+900*fb::clamp(p.lowCut)*fb::clamp(p.lowCut),sr);
        loopL=lowCutL[0].high(loopL,cut);loopR=lowCutR[0].high(loopR,cut);
        // Sustain: delay with tape wobble; feedback rises with time, short of runaway.
        float sustain=fb::clamp(p.sustain),sL=loopL,sR=loopR;
        if(sustain>.002f) {
            wobblePhase+=.8f/sr;if(wobblePhase>=1)wobblePhase-=1;
            float wob=fb::fastSinTurn(wobblePhase),deep=(1.1f+.4f*sustain)*.001f*sr*(2*fb::clamp(p.wobble));
            float time=(.005f+.495f*sustain*sustain)*sr,back=.25f+.57f*std::sqrt(sustain);
            float a=echo[0].read(time+deep*wob),b=echo[1].read(time*1.07f-deep*wob);
            echo[0].push(softLimit(loopL+b*back));echo[1].push(softLimit(loopR+a*back));
            float amount=std::min(1.f,sustain*2.5f);sL+=a*amount;sR+=b*amount;
        } else {echo[0].push(0);echo[1].push(0);}
        // Loop Mix: a level up to noon; past noon it also takes the dry away.
        float mix=fb::clamp(p.loopMix),level=std::min(1.f,mix*2)*.62f,dryKeep=mix<.5f?1:fb::fastCosTurn((mix-.5f)*.5f);
        if(!p.loop)dryKeep=1;
        keepNow+=(dryKeep-keepNow)*.003f;
        sL*=level*loopGate;sR*=level*loopGate;
        float width=fb::clamp(p.width),mid=(sL+sR)*.5f,side=(sL-sR)*.5f*width;sL=mid+side;sR=mid-side;
        const float dryL=inL,dryR=p.mono?inL:inR;
        // The dream grows the room and raises the input low cut.
        if(dreamNow<0)dreamNow=p.dream;
        dreamNow+=(fb::clamp(p.dream)-dreamNow)*.0005f;
        float low=coefficient(30+420*dreamNow*dreamNow,sr);
        float feedL=lowCutL[1].high(dryL+sL,low)*reverbGate,feedR=lowCutR[1].high(dryR+sR,low)*reverbGate;
        // Recirculating predelay, 20-80 ms.
        float time=(.02f+.06f*dreamNow)*sr,regen=fb::clamp(p.regen)*.55f;
        float pl=pre[0].read(time),pr=pre[1].read(time*1.13f);
        pre[0].push(softLimit(feedL+pr*regen));pre[1].push(softLimit(feedR+pl*regen));
        float wetL=0,wetR=0;
        reverb.process(pl,pr,dreamNow,p.tone,wetL,wetR);
        // Equal power, 50/50 at 75% of travel. Memories stay in the dry side at every position.
        float m=fb::clamp(p.reverbMix),turn=(m<.75f?m/.75f*.5f:.5f+(m-.75f)/.25f*.5f)*.25f;
        float dryLevel=1+(fb::fastCosTurn(turn)-1)*reverbGate,wetLevel=fb::fastSinTurn(turn)*.85f*(p.trails?1.f:reverbGate);
        outL=softLimit((dryL*keepNow+sL)*dryLevel+wetL*wetLevel);
        outR=softLimit((dryR*keepNow+sR)*dryLevel+wetR*wetLevel);
    }
private:
    struct Voice {float start=0,rate=1,length=0,age=0,left=1,right=1,spread=0;bool live=false;};
    float* record=nullptr;int recordSize=0,writeAt=0;float sr=48000;
    float regionStart=0,regionLength=0,memoryLevel=0,fast=0,slow=0,wobblePhase=0,reverbGate=0,loopGate=0,keepNow=1,dreamNow=-1;
    int refractory=0,active=0,gap=0;bool lastHold=false,sealed=false;
    float maxPhrase()const{return sr*1.1f;}
    Voice voice[2];fb::Random rng;Line echo[2],pre[2];Reverb reverb;OnePole lowCutL[2],lowCutR[2];
    static float glide(float v,float target,float rate){v+=(target-v)*rate;return std::fabs(target-v)<1e-4f?target:v;}
    // Always listening. A new memory starts on a picked note hard enough to push the old one out.
    void listen(float x,const Parameters& p) {
        lastHold=p.hold;
        if(!p.hold) {
            record[writeAt]=x;writeAt=writeAt+1==recordSize?0:writeAt+1;
            if(!sealed)regionLength=std::min(regionLength+1,maxPhrase());
            else {
                // A finished memory stays safe: the writer steps over it until a new one starts.
                int offset=(writeAt-int(fb::wrap(regionStart,float(recordSize)))+recordSize)%recordSize;
                if(offset<int(regionLength))writeAt=(writeAt+int(regionLength)-offset)%recordSize;
            }
        }
        float a=std::fabs(x);
        fast+=(a-fast)*(a>fast?.08f:.004f);slow+=(a-slow)*.00035f;
        memoryLevel*=.99998f;
        if(!sealed&&fast>memoryLevel)memoryLevel=fast;
        if(refractory>0)refractory--;
        // A memory ends at the phrase limit or once the note has died away.
        if(!sealed&&(regionLength>=maxPhrase()||(regionLength>.15f*sr&&fast<memoryLevel*.05f)))sealed=true;
        const float floor=p.dynamics==0?.008f:p.dynamics==1?.016f:.04f,ratio=p.dynamics==0?1.6f:p.dynamics==1?2.1f:3.f;
        const float push=p.dynamics==0?.45f:p.dynamics==1?.7f:1.05f;
        if(!p.hold&&refractory==0&&fast>floor&&fast>slow*ratio&&fast>=memoryLevel*push) {
            regionStart=float(writeAt)-.004f*sr;regionLength=.004f*sr;sealed=false;memoryLevel=fast;refractory=int(.07f*sr);
            // The old fragment ends quickly so the new memory arrives on the note.
            if(voice[active].live&&voice[active].length-voice[active].age>.008f*sr)voice[active].length=voice[active].age+.008f*sr;
        }
    }
    float pickPitch(const Parameters& p) {
        float u=fb::clamp(p.voices)*2-1,r=rng.next();
        if(u<0)return r<-u?.5f:1.f;
        if(r>=u)return 1.f;
        float s=rng.next();
        if(p.pool==PoolOctaves)return s<.8f?2.f:4.f;
        if(p.pool==PoolFifths)return s<.6f?1.4983f:2.f;
        return s<.55f?2.f:s<.8f?1.4983f:4.f;
    }
    void startFragment(const Parameters& p) {
        int next=1-active;Voice& v=voice[next];
        float f=fb::clamp(p.fragments),lo=.07f+.23f*f,hi=.14f+.86f*f;
        float want=(lo+(hi-lo)*rng.next())*sr;
        float rate=pickPitch(p),avail=std::max(64.f,regionLength);
        float length=std::min(want,avail/rate);
        v.live=true;v.age=0;v.rate=rate;v.length=length;
        float room=std::max(0.f,avail-length*rate);
        v.start=regionStart+room*rng.next()*(.25f+.75f*(1-f));
        float pan=(rng.next()*2-1),angle=(pan+1)*.25f*fb::pi;
        v.left=std::cos(angle)*1.41f;v.right=std::sin(angle)*1.41f;
        v.spread=pan*.006f*sr; // a real left/right delay, up to 6 ms
        active=next;
    }
    float at(float position)const {
        position=fb::wrap(position,float(recordSize));
        if(!(position<float(recordSize)))position=0;
        int a=int(position);float t=position-a;int b=a+1==recordSize?0:a+1;
        return record[a]+(record[b]-record[a])*t;
    }
    void playVoice(const Parameters& p,float& l,float& r) {
        Voice& v=voice[active];
        if(p.loop&&regionLength>.03f*sr&&(!v.live||v.age>=v.length-.006f*sr)) {
            if(gap>0)gap--;
            else {
                startFragment(p);
                // Below noon, gaps open between memories; from noon up they never stop arriving.
                float mix=fb::clamp(p.loopMix);
                gap=mix<.5f?int((.5f-mix)*2*voice[active].length*2*rng.next()):0;
            }
        }
        for(auto& q:voice) {
            if(!q.live)continue;
            float fade=.006f*sr,edge=std::min(q.age+1,q.length-q.age);
            if(edge<=0){q.live=false;continue;}
            float w=edge<fade?edge/fade:1;w=w*w*(3-2*w);
            float from=q.start+q.age*q.rate;
            l+=at(from-std::max(0.f,-q.spread)*q.rate)*w*q.left;r+=at(from-std::max(0.f,q.spread)*q.rate)*w*q.right;q.age+=1;
        }
    }
};
}
