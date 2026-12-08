#pragma once
#include "../shared/control-input.h"
#include "presets.h"
// Shared by browser and firmware. Behavioral model of the Pladask Elektrisk
// BAKLENGS's documented controls; no manufacturer code is used.
namespace backward {
enum Direction {Reverse,Shuffle,Forward};
enum HoldType {HoldDirect,HoldLoop,HoldLoopMuted};
struct Parameters {
    float vol=.5f,mix=.5f,mod=.2f,time=.3f,clk=.6f,loop=.5f;
    float hold=.5f,tone=1,grit=.25f,spread=.3f,grain=.5f,modRate=.5f;
    int direction=Forward,octave=1;                 // octave: 0 down, 1 normal, 2 up
    bool on=true,holding=false,spill=false,keepMemory=false;
    int holdType()const{return hold<.3334f?HoldDirect:hold<.6667f?HoldLoop:HoldLoopMuted;}
};
// Tap latches. Held past half a second it only changes the state until release,
// as both BAKLENGS footswitches do. The state flips on press, so it feels instant.
struct Latch {
    static constexpr float momentary=.5f;
    bool on=false,down=false,before=false;float held=0;
    void update(bool pressed,float dt) {
        if(pressed&&!down){before=on;on=!on;held=0;}
        if(pressed)held+=dt;
        if(!pressed&&down&&held>momentary)on=before;
        down=pressed;
    }
    // Both footswitches together open the second page: undo the first foot's flip.
    void cancel(){if(down)on=before;held=0;}
};
struct Controller {
    static constexpr float flashOn=.18f,flashOff=.18f,catchBlink=.15f,moveThreshold=.03f;
    Parameters p;fb::ControlPages pages;Latch foot[2];
    int preset=-1;Preset active{};bool hasPreset=false;
    int lastSwitch=-1,physical[2]={1,1},atLoad[2]={1,1};bool override[2]={};
    float exprRef=-1,clkRef=-1;bool exprActive=false;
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
        clkRef=f.main[4];exprActive=false;
    }
    void update(const fb::ControlInput& input,float dt) {
        bool edit=input.down[0]&&input.down[1];
        for(int i=0;i<2;i++)foot[i].update(input.down[i],dt);
        if(edit)for(auto& f:foot)f.cancel();
        bool before[6],wasEditing=pages.editing;for(int i=0;i<6;i++)before[i]=pages.picked[i];
        pages.update(input.knobs,edit,input.remote);
        if(pages.editing==wasEditing)for(int i=0;i<6;i++)if(!before[i]&&pages.picked[i])catchClock=catchBlink;
        int s=input.toggles[2];
        if(lastSwitch==1&&s!=1)step(s==2?1:-1);
        lastSwitch=s;
        for(int t=0;t<2;t++){physical[t]=input.toggles[t];if(override[t]&&physical[t]!=atLoad[t])override[t]=false;}
        // CLK follows whichever moved last: its knob or the expression pedal.
        if(exprRef<0)exprRef=input.expression;
        if(std::fabs(input.expression-exprRef)>moveThreshold){exprRef=input.expression;exprActive=true;}
        if(clkRef<0)clkRef=pages.primary[4];
        if(std::fabs(pages.primary[4]-clkRef)>moveThreshold){clkRef=pages.primary[4];exprActive=false;}
        p.vol=pages.primary[0];p.mix=pages.primary[1];p.mod=pages.primary[2];p.time=pages.primary[3];
        p.clk=exprActive?input.expression:pages.primary[4];p.loop=pages.primary[5];
        p.hold=pages.secondary[0];p.tone=pages.secondary[1];p.grit=pages.secondary[2];
        p.spread=pages.secondary[3];p.grain=pages.secondary[4];p.modRate=pages.secondary[5];
        const Preset* f=hasPreset?&active:nullptr;
        p.direction=override[0]&&f?f->direction:physical[0];p.octave=override[1]&&f?f->octave:physical[1];
        p.keepMemory=input.dips[1];p.spill=input.dips[2];p.on=foot[0].on;p.holding=foot[1].on;
        if(flashes>0){flashClock+=dt;if(flashClock>=flashOn+flashOff){flashClock=0;--flashes;}}
        if(catchClock>0)catchClock-=dt;
    }
    bool leftLight()const{return p.on!=(catchClock>0);}
    bool rightLight()const{return flashes>0?flashClock<flashOn:p.holding;}
    void demoDefaults(){foot[0].on=true;const float s[6]={.5f,1,.25f,.3f,.5f,.5f};for(int i=0;i<6;i++)pages.secondary[i]=s[i];}
};
}
