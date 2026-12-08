#pragma once
#include "../shared/dsp.h"

namespace guarded_detail {
// Loop envelopes only: sin(pi*t), 0 <= t <= 1. Symmetry restricts the
// eleventh-order Taylor polynomial to [0, pi/2]. This avoids general-purpose
// sine range reduction for each active voice. Measured error is tested against
// std::sin across the complete interval; pitch/read positions are unaffected.
inline float envelope(float t){
    float x=fb::pi*std::min(t,1.f-t);
    float x2=x*x;
    return x*(1.f+x2*(-1.f/6.f+x2*(1.f/120.f+x2*(-1.f/5040.f+x2*(1.f/362880.f-x2/39916800.f)))));
}
}
