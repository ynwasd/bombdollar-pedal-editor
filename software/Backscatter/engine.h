#pragma once
#include <cstring>
#include "controls.h"
// Backscatter: an independent clock-driven granular delay modeled on the published
// manual of the Pladask Elektrisk BAKLENGS. Original code; see SOURCES.md.
//
// The picture to keep in mind: a tape loop of about 27,000 samples and a clock that
// says how fast it runs. Everything below the clock line counts in loop samples, so
// turning CLK retunes whatever is already in memory and changes the buffer length,
// the grain size and the modulation speed together, like the hardware.
namespace backward {
class Engine {
public:
    static constexpr int memorySamples=27500;
    static constexpr float lowClock=10000,highClock=50000;
    static constexpr float baseGrain=1400; // loop samples: 140 ms at 10 kHz, 28 ms at 50 kHz
    static float clockHz(float clk){return lowClock*std::pow(highClock/lowClock,fb::clamp(clk));}
    void init(float* memory,float sampleRate,int channel) {
        data=memory;hostRate=sampleRate;side=channel>0?1.f:-1.f;
        own.state=channel>0?0x2f6e2b1u:0x51d7348u;reset();
    }
    void reset() {
        if(data)std::memset(data,0,sizeof(float)*memorySamples);
        write=0;phase=1;held=wetNow=wetLast=lowA=lowB=dcX=dcY=input=lastWet=0;inputCount=0;
        modNow=modFrom=modTo=modFade=0;modLeft=0;lag=smoothLag=400;wipe=0;wetGate=1;lastDirection=-1;
        wet=engaged=1;mixNow=.5f;gainNow=1;
        common.state=0x13579bdu;
        for(int i=0;i<2;i++){head[i].start=0;head[i].age=i?.5f:1;head[i].rate=1;head[i].live=false;}
        smoothClk=-1;
    }
    float process(float x,const Parameters& p) {
        if(!data)return x;
        if(smoothClk<0)smoothClk=p.clk;
        smoothClk+=(p.clk-smoothClk)*.0006f;
        step=clockHz(smoothClk)/hostRate;
        // Average what arrives between clock ticks; above the host rate one sample repeats.
        input+=p.on||!p.spill?x:0;inputCount++;
        phase+=step;
        while(phase>=1){phase-=1;if(inputCount>0){held=input/float(inputCount);input=0;inputCount=0;}tick(held,p);}
        // Rebuild a smooth signal from the clock-rate samples (the output filter of the hardware).
        float y=wetLast+(wetNow-wetLast)*fb::clamp(phase/std::max(step,1.f));
        float cut=std::min(clockHz(smoothClk)*.42f,250*std::pow(90.f,fb::clamp(p.tone)));
        float c=1-std::exp(-2*fb::pi*std::min(cut,hostRate*.45f)/hostRate);
        lowA+=c*(y-lowA);lowB+=c*(lowA-lowB);
        // DC blocker: reverse reads and direct feedback can drift.
        dcY=lowB-dcX+.9985f*dcY;dcX=lowB;
        float tailTarget=p.on||p.spill?1.f:0.f,engageTarget=p.on?1.f:0.f;
        wet=glide(wet,tailTarget);engaged=glide(engaged,engageTarget);
        if(engaged==0&&wet==0)return x;                 // settled bypass is exactly the input
        mixNow=glide(mixNow,fb::clamp(p.mix));gainNow=glide(gainNow,volumeGain(p.vol));
        float angle=mixNow*.5f*fb::pi,dryLevel=1+(std::cos(angle)-1)*engaged,gain=1+(gainNow-1)*engaged;
        return soft((x*dryLevel+dcY*std::sin(angle)*wet)*gain);
    }
    static float volumeGain(float v){v=fb::clamp(v);return v<.5f?4*v*v:std::pow(10.f,(16.f/20)*(2*v-1));}
private:
    struct Head {float start=0,age=0,rate=1;bool live=false;};
    float* data=nullptr;float hostRate=48000,side=1,step=1,phase=1,held=0;
    fb::Random common,own;Head head[2];
    int write=0,inputCount=0,wipe=0,modLeft=0,lastDirection=-1;
    float engaged=1,mixNow=.5f,gainNow=1,input=0,wetNow=0,wetLast=0,lowA=0,lowB=0,dcX=0,dcY=0,lastWet=0,wet=1,wetGate=1;
    float modNow=0,modFrom=0,modTo=0,modFade=0,lag=400,smoothLag=400,smoothClk=-1;
    static float soft(float x){float a=std::fabs(x);return a<=.65f?x:std::copysign(.65f+.33f*(a-.65f)/(.33f+a-.65f),x);}
    static float glide(float v,float target){v+=(target-v)*.004f;return std::fabs(target-v)<1e-4f?target:v;}
    float at(float position)const {
        position=fb::wrap(position,float(memorySamples));
        if(!(position<float(memorySamples)))position=0;
        int a=int(position);float f=position-a;int b=a+1==memorySamples?0:a+1;
        return data[a]+(data[b]-data[a])*f;
    }
    float grainLength(const Parameters& p)const{return baseGrain*std::pow(4.f,fb::clamp(p.grain)*2-1);}
    float nextRandom(float amount){float shared=common.next(),mine=own.next();return shared+(mine-shared)*fb::clamp(amount);}
    float ratio(const Parameters& p)const{return p.octave==0?.5f:p.octave==2?2.f:1.f;}
    // One tick of the virtual clock: write, advance the pointer, read two grains.
    void tick(float x,const Parameters& p) {
        if(p.direction!=lastDirection) {
            if(lastDirection>=0&&!p.keepMemory)wipe=memorySamples; // the DIR toggle resets memory
            lastDirection=p.direction;
        }
        if(wipe>0) {
            int n=std::min(wipe,96),from=memorySamples-wipe;std::memset(data+from,0,sizeof(float)*n);wipe-=n;
            wetGate+=(0-wetGate)*.1f;
        } else wetGate+=(1-wetGate)*.01f;
        const float grain=grainLength(p),r=ratio(p),margin=grain*std::max(0.f,r-1)+8,ceiling=memorySamples-grain*1.2f-16;
        const float t=fb::clamp(p.time);
        // TIME below noon: delay time. Above noon: stretch, down to frozen at maximum.
        const float span=t<.5f?2*t:1,delay=margin+(ceiling-margin)*span*span,speed=t<.5f?1:std::max(0.f,1-(t-.5f)*2);
        // LOOP: noon nothing; clockwise keeps the buffer; counter-clockwise feeds the wet back.
        float loop=fb::clamp(p.loop),keep=loop>.5f?(loop-.5f)*2:0,direct=loop<.5f?(.5f-loop)*2*1.02f:0;
        int type=p.holdType();bool mute=false;
        if(p.holding){if(type==HoldDirect){direct=1.02f;keep=0;}else{keep=1;direct=0;mute=type==HoldLoopMuted;}}
        // Looping feedback reads the stored signal, so grains, MOD and OCTAVE are not regenerated.
        int loopLength=t<.5f?std::max(64,std::min(memorySamples-1,int(delay))):memorySamples-1;
        float old=data[(write+memorySamples-loopLength)%memorySamples];
        float in=mute?0:x;
        float stored=in+old*keep*(keep>=1?1:.98f)+soft(lastWet*direct);
        stored=storeLimit(stored);
        if(p.grit>0){float bits=16-9*fb::clamp(p.grit),scale=std::pow(2.f,bits-1);stored=std::round(stored*scale)/scale;}
        data[write]=stored;write=write+1==memorySamples?0:write+1;
        pointer(p,speed,delay,margin,ceiling,t);
        modulate(p);
        float bend=std::pow(2.f,modNow*(.02f+.33f*p.mod*p.mod));
        float sum=0;
        for(auto& h:head) {
            if(h.age>=1) {
                h.age-=1;float offset=smoothLag+side*fb::clamp(p.spread)*grain*.12f*(p.direction==Shuffle?common.next():.5f);
                h.start=float(write)-std::max(margin,offset);h.rate=r;h.live=true;
            }
            float w=1-std::fabs(2*h.age-1);
            if(h.live)sum+=at(h.start+h.age*grain*h.rate*bend)*w;
            h.age+=1/grain;
        }
        wetLast=wetNow;wetNow=sum*wetGate;lastWet=wetNow;
    }
    static float storeLimit(float x){float a=std::fabs(x);return a<=.8f?x:std::copysign(.8f+.2f*(a-.8f)/(.2f+a-.8f),x);}
    void pointer(const Parameters& p,float speed,float delay,float margin,float ceiling,float t) {
        if(p.direction==Shuffle) {
            if(t<.5f){if(head[0].age+1/grainLength(p)>=1||head[1].age+1/grainLength(p)>=1)lag=margin+(delay-margin)*common.next();}
            else {
                // Frozen at maximum; toward noon the read point wanders with growing steps.
                lag+=1;float wander=speed*speed*memorySamples*.18f;
                if(head[0].age+1/grainLength(p)>=1||head[1].age+1/grainLength(p)>=1)lag+=(common.next()*2-1)*wander;
                if(lag<margin)lag=margin+(margin-lag);if(lag>ceiling)lag=margin+std::fmod(lag-ceiling,ceiling-margin);
            }
        } else {
            float velocity=p.direction==Forward?speed:-speed;
            // In the delay half forward holds a constant lag; reverse walks back through it.
            lag+=1-velocity;
            float top=t<.5f?(p.direction==Forward?delay:std::max(delay,margin+2*grainLength(p))):ceiling;
            if(p.direction==Forward&&t<.5f)lag=delay;
            if(lag>top)lag=margin;if(lag<margin)lag=margin;
        }
        // A small glide makes TIME sluggish at low clock, as the manual warns, without clicks.
        bool jumpy=p.direction==Shuffle||lag<smoothLag-1||lag>smoothLag+64;
        smoothLag=jumpy?lag:smoothLag+(lag-smoothLag)*.002f;
    }
    void modulate(const Parameters& p) {
        if(modLeft<=0){modFrom=modTo;modTo=nextRandom(p.spread)*2-1;modLeft=int(9000*std::pow(.1f,fb::clamp(p.modRate)))+64;modFade=0;}
        float length=9000*std::pow(.1f,fb::clamp(p.modRate))+64;modFade=std::min(1.f,modFade+1/length);modLeft--;
        float s=modFade*modFade*(3-2*modFade);modNow=modFrom+(modTo-modFrom)*s;
    }
};
}
