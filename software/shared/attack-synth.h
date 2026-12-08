#pragma once
#include "dsp.h"
namespace fb {
// Guitar-driven polyphonic waveshaping. No guessed note labels or bass oscillator
// bank: the input carries pitch and articulation through the nonlinear voice.
struct AttackSynth {
    Envelope envelope;
    float dc=0,low=0,band=0,out=0;
    float process(float x,float rate,float movement,float character,float octave) {
        float env=envelope.process(x,rate,.0015f,.04f+.25f*movement);
        float normalized=x/std::max(.012f,env);
        float square=std::tanh(normalized*(1.2f+4*character));
        float fold=std::sin(fb::clamp(normalized,-3,3)*(1+2.8f*character));
        float voice=fb::mix(square,fold,character*.55f);
        float upper=2*std::fabs(square)-1;
        voice=fb::mix(voice,upper,octave*.45f);
        // Remove rectifier DC before the resonant, envelope-driven tone stage.
        dc+=(voice-dc)*.0015f; voice-=dc;
        float cutoff=600+5200*(1-movement)*(.25f+.75f*fb::clamp(env*12));
        float f=2*std::sin(fb::pi*std::min(cutoff,rate*.12f)/rate);
        low+=f*band;float high=voice-low-(.8f-.4f*character)*band;band+=f*high;
        low=fb::clamp(low,-4,4);band=fb::clamp(band,-4,4);
        float driven=std::tanh((low*.75f+voice*.25f)*env*1.8f);
        out+=(driven-out)*.3f;return out;
    }
};
}
