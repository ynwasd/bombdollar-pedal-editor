#pragma once
#include "dsp.h"
namespace fb {
// New effects use an explicit boundary guard. Keep the approved Ghost Reel
// dependency unchanged; its AU wrapper supplies mirrored padding instead.
struct BoundedRing:Ring {
    float at(float position) const {
        if(!size)return 0;
        float wrapped=wrap(position,float(size));
        if(!(wrapped<float(size)))wrapped=0;
        return Ring::at(wrapped);
    }
    float delay(float samples) const {
        if(valid<2)return 0;
        samples=clamp(samples,1,float(size-1));
        return samples>valid?0:at(float(pos)-samples);
    }
};
inline float pitchRead(const BoundedRing& ring,float phase,float ratio,float window,float base=2){
    if(std::fabs(ratio-1)<.0001f)return ring.delay(base+window*.5f);
    float p=wrap(phase,1),q=wrap(p+.5f,1),weight=.5f-.5f*std::cos(2*pi*p);
    return ring.delay(base+p*window)*weight+ring.delay(base+q*window)*(1-weight);
}
}
