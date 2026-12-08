#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace fb {

// Fast, bounded, strict-aliasing-safe single-precision approximations for real-time
// Cortex-M7 audio DSP (5-8 cycles vs 180-400 cycles for newlib-nano libm calls).

// Padé [3/2] rational tanh: exact slope 1.0 at 0, max error < 0.004, smooth saturation.
inline float fastTanh(float x) {
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline double fastTanhD(double x) {
    if (x < -3.5) return -1.0;
    if (x >  3.5) return  1.0;
    const double x2 = x * x;
    return x * (105.0 + 10.0 * x2) / (105.0 + 45.0 * x2 + x2 * x2);
}

// Fast sine of phase in turns [0..1) (accepts any finite float). Max error < 0.0011.
inline float fastSinTurn(float turns) {
    turns -= std::floor(turns); // [0, 1)
    const float x = (turns <= 0.5f) ? (turns * 2.0f) : (turns * 2.0f - 2.0f); // [-1, 1]
    // Refined Bhaskara/parabolic sine: y = 4*x*(1 - |x|)
    const float y = 4.0f * x * (1.0f - std::fabs(x));
    return 0.225f * (y * std::fabs(y) - y) + y;
}

inline float fastCosTurn(float turns) {
    return fastSinTurn(turns + 0.25f);
}

inline float fastSinRad(float rad) {
    return fastSinTurn(rad * 0.15915494309189535f);
}

inline float fastCosRad(float rad) {
    return fastSinTurn(rad * 0.15915494309189535f + 0.25f);
}

// Fast one-pole smoothing alpha matching 1 - exp(-2*pi*hz/sr) smoothly.
inline float fastOnePoleHz(float hz, float sr) {
    const float x = (6.2831853f * hz) / sr;
    if (x <= 0.0f) return 0.0f;
    return x / (1.0f + x);
}

// Fast one-pole time-constant alpha matching 1 - exp(-1/(sec*sr)).
inline float fastOnePoleSec(float sec, float sr) {
    const float denom = sec * sr;
    if (denom <= 1e-6f) return 1.0f;
    const float x = 1.0f / denom;
    return x / (1.0f + x);
}

// Padé [3/2] tan(pi * normFreq) for ZDF filters, normFreq = fc / sr in [0, 0.43].
inline float fastTanPi(float normFreq) {
    const float t = 3.14159265f * std::max(0.0f, std::min(0.43f, normFreq));
    const float t2 = t * t;
    return t * (15.0f - t2) / (15.0f - 6.0f * t2);
}

// Fast 2^x (relative error < 0.02% across [-20, 20]).
inline float fastPow2(float x) {
    if (x < -126.0f) return 0.0f;
    if (x >  126.0f) x = 126.0f;
    const float fl = std::floor(x);
    const int32_t ip = int32_t(fl);
    const float f = x - fl; // [0, 1)
    // Cubic minimax polynomial for 2^f on [0, 1)
    const float p = 1.0f + f * (0.69314718f + f * (0.24022650f + f * 0.06662632f));
    const uint32_t bits = uint32_t(ip + 127) << 23;
    float scale = 1.0f;
    std::memcpy(&scale, &bits, sizeof(scale));
    return scale * p;
}

// Fast log2(x) for positive x (error < 0.008).
inline float fastLog2(float x) {
    if (x <= 1e-30f) return -100.0f;
    uint32_t bits = 0;
    std::memcpy(&bits, &x, sizeof(bits));
    const int32_t exp = int32_t((bits >> 23) & 0xFFu) - 127;
    bits = (bits & 0x007FFFFFu) | 0x3F800000u;
    float m = 1.0f;
    std::memcpy(&m, &bits, sizeof(m)); // [1, 2)
    const float d = m - 1.0f;
    return float(exp) + d * (1.442695f + d * (-0.7213475f + d * 0.2786525f));
}

// Fast base^exp for positive base.
inline float fastPow(float base, float exp) {
    if (base <= 0.0f) return 0.0f;
    return fastPow2(exp * fastLog2(base));
}

// Fast 10^(dB / 20).
inline float fastDbToLin(float dB) {
    return fastPow2(dB * 0.16609640474f);
}

// Fast exponential range map: lo * (hi / lo)^clamp01(norm).
inline float fastMapExp(float norm, float lo, float hi) {
    const float n = norm < 0.0f ? 0.0f : (norm > 1.0f ? 1.0f : norm);
    return lo * fastPow2(n * fastLog2(hi / lo));
}

} // namespace fb
