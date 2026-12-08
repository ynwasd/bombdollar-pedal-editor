#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Independent behavioral models, not manufacturer algorithms.
namespace fb {
constexpr float pi = 3.14159265358979323846f;
inline float clamp(float x, float lo=0, float hi=1) { return std::isfinite(x) ? std::max(lo,std::min(hi,x)) : lo; }
inline float mix(float a,float b,float t) { return a+(b-a)*clamp(t); }
inline float safe(float x) { return clamp(x,-1,1); }
inline float wrap(float x,float n) { if(n<=0) return 0; return x-std::floor(x/n)*n; }
struct Random {
    uint32_t state=0x13579bdu;
    float next() { state^=state<<13; state^=state>>17; state^=state<<5; return float(state&0xffffff)/16777216.f; }
};
struct Ring {
    float* data=nullptr; size_t size=0, pos=0, valid=0;
    void init(float* p,size_t n) { data=p; size=p?n:0; clear(); }
    void clear() { if(data) std::fill(data,data+size,0); pos=valid=0; }
    void push(float x) { if(!size) return; data[pos]=safe(x); pos=(pos+1)%size; valid=std::min(size,valid+1); }
    float at(float p) const {
        if(!size) return 0;
        p=wrap(p,float(size)); size_t a=size_t(p); float f=p-a;
        return data[a]+(data[(a+1)%size]-data[a])*f;
    }
    float delay(float samples) const {
        if(valid<2) return 0;
        samples=clamp(samples,1,float(size-1));
        if(samples>valid) return 0;
        return at(float(pos)-samples);
    }
    // Interpolation wraps inside the captured segment, never into live audio.
    float segment(size_t start,size_t count,float phase) const {
        if(!size || count<2 || count>size) return 0;
        phase=wrap(phase,float(count)); size_t a=size_t(phase);
        float x=data[(start+a)%size], y=data[(start+(a+1)%count)%size];
        return x+(y-x)*(phase-a);
    }
};
struct Envelope {
    float value=0;
    float process(float x,float sr,float attack=.003f,float release=.08f) {
        x=std::fabs(x); float seconds=x>value?attack:release;
        value+=(x-value)*std::min(1.f,1.f/(sr*seconds)); return value;
    }
};
struct Tone {
    float low=0,last=-1,lastSr=0,c=0;
    float process(float x,float normalized,float sr) {
        if(normalized!=last || sr!=lastSr) {
            last=normalized; lastSr=sr;
            float f=80.f*std::pow(200.f,clamp(normalized));
            c=1.f-std::exp(-2*pi*std::min(f,sr*.4f)/sr);
        }
        low+=c*(x-low); return low;
    }
};
// Public footswitch behavior shared by host tests and the hardware wrapper.
struct Gesture {
    bool on=false, held=false, previous=false, longPress=false;
    float elapsed=0;
    void update(bool down,float dt) {
        if(down && !previous) { elapsed=0; longPress=false; }
        if(down) { elapsed+=dt; if(elapsed>=.3f) longPress=true; }
        held=down && longPress;
        if(!down && previous && !longPress) on=!on;
        previous=down;
    }
};
struct ControlPages {
    float primary[6]={},secondary[6]={.5f,0,.5f,.5f,0,.5f},previous[6]={};
    bool editing=false,initialized=false,picked[6]={};
    void update(const float* physical,bool edit,const bool* remote=nullptr) {
        if(!initialized) { for(int i=0;i<6;++i) { primary[i]=physical[i]; picked[i]=true; } initialized=true; }
        if(edit!=editing) { for(auto& b:picked) b=false; editing=edit; }
        for(int i=0;i<6;++i) {
            float& target=editing?secondary[i]:primary[i];
            if(std::fabs(physical[i]-target)<.025f || (physical[i]-target)*(previous[i]-target)<0 || (remote && remote[i])) picked[i]=true;
            if(picked[i]) target=physical[i];
            previous[i]=physical[i];
        }
    }
};
// Click-free unity-ratio pitch path; overlapping moving heads at other ratios.
inline float pitchRead(const Ring& r,float phase,float ratio,float window,float base=2) {
    if(std::fabs(ratio-1)<.0001f) return r.delay(base+window*.5f);
    float p=wrap(phase,1), q=wrap(p+.5f,1);
    float w=.5f-.5f*std::cos(2*pi*p);
    return r.delay(base+p*window)*w+r.delay(base+q*window)*(1-w);
}
}
