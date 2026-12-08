#pragma once
#include "chaos-engine.h"
#include "control-input.h"
namespace chaos {
struct Controller {
    Parameters p;fb::ControlPages pages;fb::Gesture foot[2];
    void update(const fb::ControlInput& input,float dt) {
        for(int i=0;i<2;i++)foot[i].update(input.down[i],dt);
        bool edit=input.down[0]&&input.down[1];if(edit)for(auto& f:foot)f.longPress=true;
        pages.update(input.knobs,edit,input.remote);
        p.time=pages.primary[0];p.feedback=pages.primary[1];p.grain=input.dips[3]?input.expression:pages.primary[2];
        p.mix=pages.primary[3];p.fuzz=pages.primary[4];p.space=pages.primary[5];
        p.pitch=pages.secondary[0];p.scatter=pages.secondary[1];p.stutter=pages.secondary[2];p.tone=pages.secondary[3];p.synth=pages.secondary[4];p.spread=pages.secondary[5];
        p.direction=input.toggles[0];p.pattern=input.toggles[1];p.routing=input.toggles[2];
        p.crush=input.dips[1];p.octaves=input.dips[2];p.on=foot[0].on;p.freeze=foot[1].on;
        p.slam=foot[0].held&&!edit;p.burst=foot[1].held&&!edit;
    }
    void demoDefaults(){foot[0].on=true;pages.secondary[1]=.6f;pages.secondary[2]=.3f;pages.secondary[3]=.75f;pages.secondary[4]=.3f;}
};
}
