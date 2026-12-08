#pragma once
#include "engine.h"
#include "../shared/control-input.h"
#include <cmath>
namespace lanes {
// Middle switch: left Major, middle Perfect (4ths, 5ths, octaves only), right Minor.
// Down intervals stay in the key of the played note (down a 3rd from C major is A).
constexpr int kSteps=11;
constexpr int kIntervals[3][kSteps]={
    {-12,-10,-7,-5,-3,0,4,5,7,11,12},
    {-24,-19,-12,-7,-5,0,5,7,12,19,24},
    {-12,-10,-7,-5,-4,0,3,5,7,10,12},
};
struct Controller {
    Parameters p;
    fb::Gesture foot[2];
    int step=kSteps/2, scale=1, semitones=0;
    void update(const fb::ControlInput& input,float dt) {
        for(int i=0;i<2;++i) foot[i].update(input.down[i],dt);
        p.size=input.dips[3]?input.expression:input.knobs[0]; p.mix=input.knobs[1];
        // Interval knob snaps to eleven steps; 0.6-step hysteresis stops a knob resting
        // on a boundary from flickering between two intervals.
        const float position=fb::clamp(input.knobs[2])*(kSteps-1);
        if(std::fabs(position-step)>.6f) step=int(std::lround(position));
        scale=input.toggles[1]; semitones=kIntervals[scale][step];
        p.ratio=std::exp2(semitones/12.f);
        p.error=input.knobs[3]; p.sustain=input.knobs[4]; p.pitchMix=input.knobs[5];
        p.errorType=input.toggles[0]; p.fade=1; p.animate=input.toggles[2];
        p.glitch=foot[0].on; p.freeze=foot[1].on; p.halfSpeed=input.dips[1]; p.duck=input.dips[2]?.7f:0;
    }
};
}
