#pragma once
#include <algorithm>
#include <cmath>
#include "fast-math.h"

namespace fb {

// 4x-oversampled, 64-bit leapfrog saturating State Variable Filter
// Modeled directly on the Ghidra analysis of fracture::StateVariableFilter::processSample (0x00037dbc):
// - 4x oversampling: f = 2 * sin(pi * cutoff / (4 * sampleRate))
// - Dual interleaved bandpass states (bp1, bp2) saturated with cubic pre-shaping + tanh() on alternate sub-steps
// - Algebraic sigmoid damping feedback: bp / sqrt(bp^2 + 1) inside the resonance loop (never squeals or blows up)
struct FractureSVF {
    double lp = 0.0;
    double hp = 0.0;
    double bp1 = 0.0;
    double notch = 0.0;
    double bp2 = 0.0;
    double prevLp = 0.0;

    void reset() {
        lp = hp = bp1 = notch = bp2 = prevLp = 0.0;
    }

    static inline double cubicPreClip(double v) {
        if (v > 1.41421356) v = 1.41421356;
        else if (v < -1.41421356) v = -1.41421356;
        if (v > 1.0 || v < -1.0) {
            v = v - (v * v * v) / 6.0;
        }
        return v;
    }

    // mode: 0 = Lowpass, 1 = Highpass, 2 = Bandpass, 3 = Notch, 4 = Warm Body (LP + resonant BP punch)
    float process(float inSample, float cutoffHz, float resonance, int mode, float sampleRate) {
        if (!(inSample == inSample) || !std::isfinite(inSample)) {
            inSample = 0.0f;
        }
        const double x = static_cast<double>(inSample);
        const float maxFc = std::min(18000.0f, sampleRate * 0.45f);
        const float fc = std::max(20.0f, std::min(maxFc, cutoffHz));
        const float res = std::max(0.0f, std::min(1.94f, resonance));

        const double q = 2.0 - static_cast<double>(res);
        constexpr double kPi = 3.14159265358979323846;
        // t in [0, 0.354]: degree-5 Taylor for sin(t) is accurate to < 1e-6 and 40x faster than libm sin()
        const double t = (static_cast<double>(fc) * kPi) / (static_cast<double>(sampleRate) * 4.0);
        const double t2 = t * t;
        const double f = 2.0 * (t * (1.0 - t2 * (1.0 / 6.0 - t2 / 120.0)));

        double d4 = bp1;
        double d8 = bp2;

        // Sub-step 1 of 4
        d4 = cubicPreClip(d4);
        double d11 = prevLp + f * d8;
        double d9 = std::sqrt(d8 * d8 + 1.0);
        double d10 = (d9 == 0.0) ? 0.0 : (d8 / d9);
        d8 = d8 + f * ((x - d11) - q * d10);
        d4 = fastTanhD(d4);
        prevLp = d11;

        // Sub-step 2 of 4
        d8 = cubicPreClip(d8);
        d11 = d11 + f * d4;
        d9 = std::sqrt(d4 * d4 + 1.0);
        d10 = (d9 == 0.0) ? 0.0 : (d4 / d9);
        d4 = d4 + f * ((x - d11) - q * d10);
        d8 = fastTanhD(d8);
        prevLp = d11;

        // Sub-step 3 of 4
        d4 = cubicPreClip(d4);
        d11 = d11 + f * d8;
        d9 = std::sqrt(d8 * d8 + 1.0);
        d10 = (d9 == 0.0) ? 0.0 : (d8 / d9);
        d8 = d8 + f * ((x - d11) - q * d10);
        d4 = fastTanhD(d4);
        prevLp = d11;

        // Sub-step 4 of 4
        d8 = cubicPreClip(d8);
        d11 = d11 + f * d4;
        d9 = std::sqrt(d4 * d4 + 1.0);
        d10 = (d9 == 0.0) ? 0.0 : (d4 / d9);
        const double hpOut = (x - d11) - q * d10;
        bp2 = fastTanhD(d8);
        prevLp = d11;
        lp = d11;
        hp = hpOut;
        bp1 = d4 + f * hpOut;
        notch = d11 + hpOut;

        switch (mode) {
            case 0: return static_cast<float>(lp);
            case 1: return static_cast<float>(hp);
            case 2: return static_cast<float>(bp1);
            case 3: return static_cast<float>(notch);
            default: return static_cast<float>(lp + 0.52 * bp1);
        }
    }

    // Loudness-compensated pre-driven helper:
    // Scales guitar-level signals into the 4x leapfrog tanh + x/sqrt(x^2+1) nonlinear range
    // and divides back down so RMS loudness stays matched while harmonic density & resonant body increase.
    float processDriven(float inSample, float cutoffHz, float resonance, float drive, int mode, float sampleRate) {
        const float drv = std::max(1.0f, std::min(8.0f, drive));
        const float y = process(inSample * drv, cutoffHz, resonance, mode, sampleRate);
        // Unity small-signal gain with mild saturation makeup + resonance energy trim
        const float resTrim = 1.0f / (1.0f + 0.22f * std::max(0.0f, resonance - 0.8f));
        const float modeTrim = (mode == 4) ? 0.84f : ((mode == 2) ? 1.15f : 0.95f);
        const float comp = (1.0f / drv) * (1.0f + 0.14f * (drv - 1.0f)) * resTrim * modeTrim;
        return y * comp;
    }
};

} // namespace fb
