#pragma once
#include "dsp.h"

namespace fb {
// Normalized board state, also supplied by the browser. MIDI overrides are
// resolved by the I/O wrapper; ControlPages needs the flags for immediate pickup.
struct ControlInput {
    float knobs[6]={}, expression=.5f;
    int toggles[3]={1,1,1};
    bool dips[4]={}, down[2]={}, remote[6]={};
};
template<class Hardware> ControlInput readControls(Hardware& hw) {
    ControlInput input;
    for(int i=0;i<6;++i) { input.knobs[i]=hw.value[i]; input.remote[i]=hw.overrideMidi[i]; }
    for(int i=0;i<3;++i) input.toggles[i]=hw.toggle(i);
    for(int i=0;i<4;++i) input.dips[i]=hw.dip(i);
    for(int i=0;i<2;++i) input.down[i]=hw.sw[i].Pressed();
    input.expression=hw.expression.Value();
    return input;
}
}
