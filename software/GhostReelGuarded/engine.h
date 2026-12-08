#pragma once
#include "../GhostReel/controls.h"
#include "optimized-engine.h"
#include "optimized-engine-v2.h"

namespace guarded {
// Optimized engine plus the original mirrored-memory guard. Browser and pedal
// share optimized-engine.h (v3); frozen approved sources remain intact.
// Callers supply one extra echo sample beyond the desired logical ring length.
// The engine reads echo before pushing: the mirror keeps its rounded end index
// equal to the first sample for each call, without changing logical delay size.
template<int N> class Engines {
    guarded_detail::MultiEngine<N> core;
    float* echoStorage[N]={};
    size_t echoLength=0;
public:
    static constexpr size_t historySamples=48000*60;
    static constexpr size_t echoSamples=96016;
    static constexpr size_t echoStorageSamples=echoSamples+1;
    void init(int channel,float* history,size_t historyLength,float* echo,size_t allocatedEchoSamples,float rate){
        echoStorage[channel]=echo;echoLength=echo&&allocatedEchoSamples>1?allocatedEchoSamples-1:0;
        core.init(channel,history,historyLength,echoLength?echo:nullptr,echoLength,rate);
    }
    void initSpace(int channel,float* memory){core.initSpace(channel,memory);}
    void process(const float* input,float* output,const ghostreel::Parameters& parameters,bool freeze){
        if(echoLength)for(int c=0;c<N;++c)echoStorage[c][echoLength]=echoStorage[c][0];
        core.process(input,output,parameters,freeze);
    }
    float fragmentsOnly(int channel) const { return core.fragmentsOnly(channel); }
    size_t recorded() const { return core.recorded(); }
};
// Both pedal channels in one engine: identical control work is done once.
using StereoEngine=Engines<2>;
// One channel, with the approved per-channel call shape (tests and tools).
class Engine {
    Engines<1> engine;
public:
    static constexpr size_t historySamples=48000*60,echoSamples=96016,echoStorageSamples=echoSamples+1;
    void init(float* history,size_t historyLength,float* echo,size_t allocatedEchoSamples,float rate){engine.init(0,history,historyLength,echo,allocatedEchoSamples,rate);}
    void initSpace(float* memory){engine.initSpace(0,memory);}
    float process(float input,const ghostreel::Parameters& parameters,bool freeze){float output;engine.process(&input,&output,parameters,freeze);return output;}
    float fragmentsOnly() const { return engine.fragmentsOnly(0); }
    size_t recorded() const { return engine.recorded(); }
};

// Optimized v2 (October 8-9), unchanged, for side-by-side timing only.
class EngineV2:public guarded_v2_detail::Engine {
    float* echoStorage=nullptr;
    size_t echoLength=0;
public:
    void init(float* history,size_t historyLength,float* echo,size_t allocatedEchoSamples,float rate){
        echoStorage=echo;echoLength=echo&&allocatedEchoSamples>1?allocatedEchoSamples-1:0;
        guarded_v2_detail::Engine::init(history,historyLength,echoLength?echo:nullptr,echoLength,rate);
    }
    float process(float input,const ghostreel::Parameters& parameters,bool freeze){
        if(echoLength)echoStorage[echoLength]=echoStorage[0];
        return guarded_v2_detail::Engine::process(input,parameters,freeze);
    }
};
}
