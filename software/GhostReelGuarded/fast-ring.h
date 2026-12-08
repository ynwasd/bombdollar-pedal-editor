#pragma once
#include "../shared/dsp.h"

namespace guarded_detail {
// Same interpolation and floating-point wrapping as fb::Ring. Replace integer
// division only where bounded indices prove at most one subtraction is needed.
struct FastRing:fb::Ring {
    void push(float x){
        if(!size)return;
        data[pos]=fb::safe(x);
        if(++pos==size)pos=0;
        valid=std::min(size,valid+1);
    }
    float at(float p)const{
        if(!size)return 0;
        if(p<0 || p>=float(size))p=fb::wrap(p,float(size));
        size_t a=size_t(p);float f=p-a;
        // Preserve the guarded mirrored endpoint if rounding produces size.
        size_t next=a+1;if(next>=size)next-=size;
        return data[a]+(data[next]-data[a])*f;
    }
    float delay(float samples)const{
        if(valid<2)return 0;
        samples=fb::clamp(samples,1,float(size-1));
        if(samples>valid)return 0;
        return at(float(pos)-samples);
    }
    float segment(size_t start,size_t count,float phase)const{
        if(!size || count<2 || count>size)return 0;
        if(phase<0 || phase>=float(count))phase=fb::wrap(phase,float(count));
        size_t a=size_t(phase);
        size_t next=a+1;if(next>=count)next-=count;
        size_t xIndex=start+a;if(xIndex>=size)xIndex-=size;
        size_t yIndex=start+next;if(yIndex>=size)yIndex-=size;
        float x=data[xIndex],y=data[yIndex];
        return x+(y-x)*(phase-a);
    }
};
}
