#pragma once
#include "../shared/control-input.h"
#include "presets.h"
// Shared by browser and firmware. Behavioral model of the Red Panda Particle 2's
// documented controls; no manufacturer or Puremagnetik Lore code is used.
namespace dustcircuit {
struct Parameters {
    float time=.35f,feedback=.45f,grain=.4f,density=.55f,mod=.4f,mix=.5f;
    float pitch=.75f,filter=.7f,rate=.4f,reverse=.2f,autofreeze=0,spread=.5f;
    int family=1,motion=2,steps=2; // Delay/Pitch delay/Pitch; Random/Density/LFO; scale
    bool on=true,freeze=false,scatter=false,stutter=false,cascade=false,spill=false;
};
struct Controller {
    static constexpr float flashOn=.18f,flashOff=.18f,catchBlink=.15f,moveThreshold=.03f;
    Parameters p;fb::ControlPages pages;fb::Gesture foot[2];
    int preset=-1;           // factory index; -1 when playing by hand or after a custom load
    Preset active{};bool hasPreset=false; // values currently loaded (factory or saved in the demo)
    int lastSwitch=-1,physical[2]={1,1},atLoad[2]={1,1};bool override[2]={};
    float exprRef=-1,grainRef=-1;bool exprActive=false;
    float flashClock=0,catchClock=0;int flashes=0;
    // Middle -> right steps forward, middle -> left steps back; wraps around.
    void step(int direction) {
        int next=preset<0?(direction>0?0:presetCount-1):(preset+direction+presetCount)%presetCount;
        load(next);flashes=(next==0&&direction>0)?2:1;flashClock=0;
    }
    // Stored values change immediately; each knob must sweep past its value to take over.
    void load(int index){if(index<0||index>=presetCount)return;apply(factory[index]);preset=index;}
    void apply(const Preset& f) {
        active=f;hasPreset=true;preset=-1;
        for(int i=0;i<6;i++){pages.primary[i]=f.main[i];pages.secondary[i]=f.second[i];pages.picked[i]=false;}
        for(int t=0;t<2;t++){override[t]=true;atLoad[t]=physical[t];}
        grainRef=f.main[2];exprActive=false;
    }
    void update(const fb::ControlInput& input,float dt) {
        for(int i=0;i<2;i++)foot[i].update(input.down[i],dt);
        bool edit=input.down[0]&&input.down[1];if(edit)for(auto& f:foot)f.longPress=true;
        bool before[6],wasEditing=pages.editing;for(int i=0;i<6;i++)before[i]=pages.picked[i];
        pages.update(input.knobs,edit,input.remote);
        if(pages.editing==wasEditing)for(int i=0;i<6;i++)if(!before[i]&&pages.picked[i])catchClock=catchBlink;
        int s=input.toggles[2];
        if(lastSwitch==1&&s!=1)step(s==2?1:-1);
        lastSwitch=s;
        for(int t=0;t<2;t++){physical[t]=input.toggles[t];if(override[t]&&physical[t]!=atLoad[t])override[t]=false;}
        // Grain size follows whichever moved last: its knob or the expression pedal.
        // A parked or unplugged pedal never moves, so the knob stays in charge.
        if(exprRef<0)exprRef=input.expression;
        if(std::fabs(input.expression-exprRef)>moveThreshold){exprRef=input.expression;exprActive=true;}
        if(grainRef<0)grainRef=pages.primary[2];
        if(std::fabs(pages.primary[2]-grainRef)>moveThreshold){grainRef=pages.primary[2];exprActive=false;}
        const Preset* f=hasPreset?&active:nullptr;
        p.time=pages.primary[0];p.feedback=pages.primary[1];p.grain=exprActive?input.expression:pages.primary[2];
        p.density=pages.primary[3];p.mod=pages.primary[4];p.mix=pages.primary[5];
        p.pitch=pages.secondary[0];p.filter=pages.secondary[1];p.rate=pages.secondary[2];
        p.reverse=pages.secondary[3];p.autofreeze=pages.secondary[4];p.spread=pages.secondary[5];
        p.family=override[0]&&f?f->engine:physical[0];p.motion=override[1]&&f?f->motion:physical[1];
        p.steps=f?f->steps:2;p.cascade=input.dips[1]||(f&&f->cascade);
        p.spill=input.dips[2];p.on=foot[0].on;p.freeze=foot[1].on;
        p.scatter=foot[0].held&&!edit;p.stutter=foot[1].held&&!edit;
        if(flashes>0){flashClock+=dt;if(flashClock>=flashOn+flashOff){flashClock=0;--flashes;}}
        if(catchClock>0)catchClock-=dt;
    }
    // Left: engaged, briefly inverted when a knob catches its saved value.
    bool leftLight()const{return p.on!=(catchClock>0);}
    // Right: frozen/stuttering, overridden by one flash per preset step (two on wrap to 1).
    bool rightLight(bool frozen)const{return flashes>0?flashClock<flashOn:frozen;}
    void demoDefaults(){foot[0].on=true;const float s[6]={.7917f,.7f,.4f,.2f,0,.5f};for(int i=0;i<6;i++)pages.secondary[i]=s[i];}
};
}
