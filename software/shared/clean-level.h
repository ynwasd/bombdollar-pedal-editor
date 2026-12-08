#pragma once
#include <cmath>
namespace fb {
// Static clean makeup, only on the wet output, outside all feedback paths.
// Reference build switch exists for repeatable before/after tests.
inline float cleanLevelGain(float gain){
#ifdef FUNBOX_UNCOMPENSATED
 return 1.f;
#else
 return gain;
#endif
}
inline float cleanLevel(float wet,float gain){
#ifdef FUNBOX_UNCOMPENSATED
 return wet;
#else
 const float x=wet*gain,a=std::fabs(x);
 // Linear below 0.65 full-scale; reserve headroom for extremes, never affect dry.
 return a<=.65f?x:std::copysign(.65f+.32f*(a-.65f)/(.32f+a-.65f),x);
#endif
}
}
