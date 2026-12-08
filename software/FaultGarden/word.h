#pragma once
#include <cstdint>
#include <cmath>
#include "../shared/dsp.h"
// Q23 conversion and reduction adapted from GlitchNoiseJUCE GlitchEngine.h,
// MIT, copyright (c) 2026 EsionHsrahLatigid. Unsigned operations replace signed
// negative left shifts; signed restoration is defined by int64 subtraction.
namespace fault {
// ORIGINAL (October 4) bit reduction and bit slip. Kept unchanged: DIP2 crush
// (slip 0) still uses it in both versions, and Engine::original uses it for
// slips too (browser comparison only). Its slips have two faults (diagnosis
// REPORT.md, October 11): a downward slip is an UNSIGNED right shift, so any
// negative sample, however quiet, becomes a huge positive number clipped to
// +1.0 (full scale); an upward slip multiplies by 2, 4 or 8 up to full scale.
inline float word(float x,int bits,int slip){
 int32_t q=int32_t(std::lrint(fb::clamp(x,-1.f,1.f)*8388607));
 unsigned drop=unsigned(std::clamp(23-bits,0,19));uint32_t u=uint32_t(q)&(~uint32_t(0)<<drop);
 if(slip>0)u<<=unsigned(slip);else if(slip<0)u>>=unsigned(-slip);
 int64_t signedValue=(u&0x80000000u)?int64_t(u)-4294967296LL:int64_t(u);
 return fb::clamp(float(signedValue)/8388607.f,-1.f,1.f);
}
// FIXED bit slip (October 11, 2026). The same bit reduction, then a SIGNED
// shift: a downward slip divides by 2, 4 or 8 and keeps the sample's sign; an
// upward slip multiplies by 2, 4 or 8 and is clipped at +/-ceiling, which the
// engine sets from the playing level (Engine::slipCeiling). With slip 0 the
// result equals word(x,bits,0) exactly.
inline float slipWord(float x,int bits,int slip,float ceiling){
 int32_t q=int32_t(std::lrint(fb::clamp(x,-1.f,1.f)*8388607));
 unsigned drop=unsigned(std::clamp(23-bits,0,19));uint32_t u=uint32_t(q)&(~uint32_t(0)<<drop);
 int64_t v=(u&0x80000000u)?int64_t(u)-4294967296LL:int64_t(u);
 if(slip>0)v*=int64_t(1)<<slip;else if(slip<0)v/=int64_t(1)<<(-slip); // division keeps the sign
 return fb::clamp(float(v)/8388607.f,-ceiling,ceiling);
}
}
