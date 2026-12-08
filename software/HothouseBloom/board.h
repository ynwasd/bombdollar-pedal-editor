#pragma once
#include "daisy_seed.h"
#include "util/CpuLoadMeter.h"
#include "../shared/control-input.h"
// Independent adapter using Cleveland Music Co.'s documented Hothouse pin map.
// Pin source and revision: SOURCES.md. No bootloader gesture, MIDI or spare ADC.
 struct HothouseBoard {
 daisy::DaisySeed seed;daisy::AnalogControl knob[6];daisy::Switch sw[8];daisy::Led led[2];daisy::CpuLoadMeter load;bool overload=false;uint16_t overloadBlocks=0;
 void resetLoad(){load.Reset();overload=false;overloadBlocks=0;}
 void init(bool boost = false){
  using namespace daisy;seed.Configure();seed.Init(boost);seed.SetAudioBlockSize(48);load.Init(seed.AudioSampleRate(),48);
  const Pin kp[]={seed::D16,seed::D17,seed::D18,seed::D19,seed::D20,seed::D21};AdcChannelConfig cfg[6];
  for(int i=0;i<6;i++)cfg[i].InitSingle(kp[i]);seed.adc.Init(cfg,6);
  for(int i=0;i<6;i++)knob[i].Init(seed.adc.GetPtr(i),seed.AudioCallbackRate());
  const Pin sp[]={seed::D25,seed::D26,seed::D9,seed::D10,seed::D7,seed::D8,seed::D5,seed::D6};
  for(int i=0;i<8;i++)sw[i].Init(sp[i]);led[0].Init(seed::D22,false,seed.AudioCallbackRate());led[1].Init(seed::D23,false,seed.AudioCallbackRate());seed.adc.Start();
 }
 fb::ControlInput controls(){load.OnBlockStart();fb::ControlInput in;for(auto&s:sw)s.Debounce();for(int i=0;i<6;i++)in.knobs[i]=knob[i].Process();for(int i=0;i<3;i++)in.toggles[i]=sw[2+2*i].Pressed()?0:(sw[3+2*i].Pressed()?2:1);for(int i=0;i<2;i++)in.down[i]=sw[i].Pressed();return in;}
 void lights(bool a,bool b){led[0].Set(a);led[1].Set(b);for(auto&l:led)l.Update();load.OnBlockEnd();if(load.GetAvgCpuLoad()>.96f){if(++overloadBlocks>=64)overload=true;}else{overloadBlocks=0;}}
 bool safety(daisy::AudioHandle::InputBuffer in,daisy::AudioHandle::OutputBuffer out,size_t n){if(!overload)return false;for(size_t i=0;i<n;i++){out[0][i]=in[0][i];out[1][i]=in[1][i];}bool blink=(daisy::System::GetNow()/100)%2;lights(blink,blink);return true;}
};
