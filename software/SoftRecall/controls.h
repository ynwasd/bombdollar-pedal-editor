#pragma once
#include "../shared/control-input.h"
#include "presets.h"
// Shared by browser and firmware. Behavioral model of the NativeAudio Sweet Pine's
// published manual; no manufacturer code is used.
namespace softrecall {
enum Pool {PoolFull,PoolOctaves,PoolFifths};
struct Parameters {
    float loopMix=.5f,fragments=1,voices=.5f,reverbMix=.5f,dream=.5f,sustain=.5f;
    float tone=.6f,width=1,lowCut=.25f,regen=.35f,wobble=.5f;
    int dynamics=1,pool=PoolFull;                  // dynamics: 0 light touch, 1 normal, 2 hard hits only
    bool reverb=true,loop=true,hold=false,trails=true,mono=true;
};
// Reverb footswitch: tap toggles; held past half a second it only lasts while held.
struct MomentarySwitch {
    static constexpr float momentary=.5f;
    bool on=false,down=false,before=false;float held=0;
    void update(bool pressed,float dt) {
        if(pressed&&!down){before=on;on=!on;held=0;}
        if(pressed)held+=dt;
        if(!pressed&&down&&held>momentary)on=before;
        down=pressed;
    }
    void cancel(){if(down)on=before;held=0;}
};
// Micro-Loop footswitch: tap toggles; hold keeps a memory until the next press.
struct LoopSwitch {
    static constexpr float holdTime=.5f;
    bool on=false,infinite=false,down=false,consumed=false;float held=0;
    void update(bool pressed,float dt) {
        if(pressed&&!down){held=0;consumed=false;}
        if(pressed){held+=dt;if(held>=holdTime&&!consumed){consumed=true;if(on&&!infinite)infinite=true;else on=true;}}
        if(!pressed&&down&&!consumed){if(infinite)infinite=false;else on=!on;}
        down=pressed;
    }
    void cancel(){consumed=true;}
};
struct Controller {
    static constexpr float flashOn=.18f,flashOff=.18f,catchBlink=.15f,moveThreshold=.03f;
    Parameters p;fb::ControlPages pages;MomentarySwitch left;LoopSwitch right;
    int preset=-1;Preset active{};bool hasPreset=false;
    int lastSwitch=-1,physical[2]={1,1},atLoad[2]={1,1};bool override[2]={};
    float exprRef=-1,knobRef=-1;bool exprActive=false;int exprTarget=4;
    float flashClock=0,catchClock=0;int flashes=0;
    void step(int direction) {
        int next=preset<0?(direction>0?0:presetCount-1):(preset+direction+presetCount)%presetCount;
        load(next);flashes=(next==0&&direction>0)?2:1;flashClock=0;
    }
    void load(int index){if(index<0||index>=presetCount)return;apply(factory[index]);preset=index;}
    void apply(const Preset& f) {
        active=f;hasPreset=true;preset=-1;
        for(int i=0;i<6;i++){pages.primary[i]=f.main[i];pages.secondary[i]=f.second[i];pages.picked[i]=false;}
        for(int t=0;t<2;t++){override[t]=true;atLoad[t]=physical[t];}
        knobRef=-1;exprActive=false;
    }
    void update(const fb::ControlInput& input,float dt) {
        bool edit=input.down[0]&&input.down[1];
        left.update(input.down[0],dt);right.update(input.down[1],dt);
        if(edit){left.cancel();right.cancel();}
        bool before[6],wasEditing=pages.editing;for(int i=0;i<6;i++)before[i]=pages.picked[i];
        pages.update(input.knobs,edit,input.remote);
        if(pages.editing==wasEditing)for(int i=0;i<6;i++)if(!before[i]&&pages.picked[i])catchClock=catchBlink;
        int s=input.toggles[2];
        if(lastSwitch==1&&s!=1)step(s==2?1:-1);
        lastSwitch=s;
        for(int t=0;t<2;t++){physical[t]=input.toggles[t];if(override[t]&&physical[t]!=atLoad[t])override[t]=false;}
        // The expression pedal shares one chosen knob; whichever moved last owns it.
        int target=std::min(5,int(fb::clamp(pages.secondary[5])*6));
        if(target!=exprTarget){exprTarget=target;knobRef=-1;exprActive=false;}
        if(exprRef<0)exprRef=input.expression;
        if(std::fabs(input.expression-exprRef)>moveThreshold){exprRef=input.expression;exprActive=true;}
        if(knobRef<0)knobRef=pages.primary[exprTarget];
        if(std::fabs(pages.primary[exprTarget]-knobRef)>moveThreshold){knobRef=pages.primary[exprTarget];exprActive=false;}
        float k[6];for(int i=0;i<6;i++)k[i]=pages.primary[i];
        if(exprActive)k[exprTarget]=input.expression;
        p.loopMix=k[0];p.fragments=k[1];p.voices=k[2];p.reverbMix=k[3];p.dream=k[4];p.sustain=k[5];
        p.tone=pages.secondary[0];p.width=pages.secondary[1];p.lowCut=pages.secondary[2];p.regen=pages.secondary[3];p.wobble=pages.secondary[4];
        const Preset* f=hasPreset?&active:nullptr;
        p.dynamics=override[0]&&f?f->dynamics:physical[0];p.pool=override[1]&&f?f->pool:physical[1];
        p.reverb=left.on;p.loop=right.on;p.hold=right.infinite&&right.on;p.trails=input.dips[2];p.mono=input.dips[0];
        if(flashes>0){flashClock+=dt;if(flashClock>=flashOn+flashOff){flashClock=0;--flashes;}}
        if(catchClock>0)catchClock-=dt;
    }
    bool leftLight()const{return p.reverb!=(catchClock>0);}
    // Original: sage while on, burnt orange while held. One colour here, so a hold blinks slowly.
    bool rightLight(float clock)const{return flashes>0?flashClock<flashOn:p.hold?std::fmod(clock,.8f)<.4f:p.loop;}
    void demoDefaults(){left.on=right.on=true;const float s[6]={.6f,1,.25f,.35f,.5f,.75f};for(int i=0;i<6;i++)pages.secondary[i]=s[i];}
};
}
