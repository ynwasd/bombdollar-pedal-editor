#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "../shared/dsp.h"
#include "../shared/fast-math.h"
#include "deep-params.h"

namespace hhsignalwreck {

#if defined(__GNUC__) && !defined(__clang__)
#define SIGNAL_WRECK_FAST __attribute__((optimize("O2")))
#else
#define SIGNAL_WRECK_FAST
#endif

// SDRAM arena layout:
// - Glitch stereo buffer: 115,200 frames * 2 (2.4 s @ 48 kHz = 230,400 floats)
// - Time/Tape stereo delay: 48,000 frames * 2 (1.0 s @ 48 kHz = 96,000 floats)
// Total SDRAM: 326,400 floats (~1.31 MB).
static constexpr size_t kGlitchMaxFrames = 115200;
static constexpr size_t kTimeMaxFrames   = 48000;
static constexpr size_t kTotalFloats     = (kGlitchMaxFrames + kTimeMaxFrames) * 2;

namespace detail {

inline float mapLog(float norm, float lo, float hi) {
    return fb::fastMapExp(norm, lo, hi);
}

inline float softClip(float x) {
    return fb::fastTanh(x);
}

inline float readLinearMono(const float* buf, int len, float pos) {
    if (len <= 1) return buf[0];
    while (pos < 0.0f) pos += float(len);
    while (pos >= float(len)) pos -= float(len);
    int i0 = int(pos);
    if (i0 < 0) i0 = 0;
    if (i0 >= len) i0 = len - 1;
    const int i1 = (i0 + 1 < len) ? (i0 + 1) : 0;
    const float f = pos - float(i0);
    return buf[i0] + (buf[i1] - buf[i0]) * f;
}

inline void readLinearStereo(const float* buf, int frames, float pos, float& outL, float& outR) {
    if (frames <= 1) { outL = buf[0]; outR = buf[1]; return; }
    while (pos < 0.0f) pos += float(frames);
    while (pos >= float(frames)) pos -= float(frames);
    int i0 = int(pos);
    if (i0 < 0) i0 = 0;
    if (i0 >= frames) i0 = frames - 1;
    const int i1 = (i0 + 1 < frames) ? (i0 + 1) : 0;
    const float f = pos - float(i0);
    outL = buf[i0 * 2]     + (buf[i1 * 2]     - buf[i0 * 2])     * f;
    outR = buf[i0 * 2 + 1] + (buf[i1 * 2 + 1] - buf[i0 * 2 + 1]) * f;
}

struct Biquad {
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float z1 = 0.0f, z2 = 0.0f;

    void reset() { z1 = z2 = 0.0f; }

    inline float process(float x) {
        const float y = x * b0 + z1;
        z1 = x * b1 + z2 - a1 * y;
        z2 = x * b2 - a2 * y;
        return y;
    }

    void setLowPass(float sr, float freq, float q) {
        const float fc = std::max(20.0f, std::min(sr * 0.45f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float alpha = std::sin(w0) / (2.0f * std::max(0.2f, q));
        const float cosw = std::cos(w0);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f - cosw) * 0.5f) / a0;
        b1 = (1.0f - cosw) / a0;
        b2 = b0;
        a1 = (-2.0f * cosw) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setHighPass(float sr, float freq, float q) {
        const float fc = std::max(10.0f, std::min(sr * 0.45f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float alpha = std::sin(w0) / (2.0f * std::max(0.2f, q));
        const float cosw = std::cos(w0);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f + cosw) * 0.5f) / a0;
        b1 = -(1.0f + cosw) / a0;
        b2 = b0;
        a1 = (-2.0f * cosw) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setBandPass(float sr, float freq, float q) {
        const float fc = std::max(40.0f, std::min(sr * 0.45f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float alpha = std::sin(w0) / (2.0f * std::max(0.2f, q));
        const float cosw = std::cos(w0);
        const float a0 = 1.0f + alpha;
        b0 = alpha / a0;
        b1 = 0.0f;
        b2 = -alpha / a0;
        a1 = (-2.0f * cosw) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setPeaking(float sr, float freq, float q, float gainDb) {
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float fc = std::max(20.0f, std::min(sr * 0.45f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float alpha = std::sin(w0) / (2.0f * std::max(0.2f, q));
        const float cosw = std::cos(w0);
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * cosw) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = (-2.0f * cosw) / a0;
        a2 = (1.0f - alpha / A) / a0;
    }

    void setLowShelf(float sr, float freq, float gainDb) {
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float fc = std::max(20.0f, std::min(sr * 0.40f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float cosw = std::cos(w0);
        const float alpha = std::sin(w0) * 0.5f * std::sqrt(std::max(0.01f, (A + 1.0f / A) * (1.0f / 0.707f - 1.0f) + 2.0f));
        const float twoSqrtA = 2.0f * std::sqrt(A) * alpha;
        const float a0 = (A + 1.0f) + (A - 1.0f) * cosw + twoSqrtA;
        b0 = (A * ((A + 1.0f) - (A - 1.0f) * cosw + twoSqrtA)) / a0;
        b1 = (2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosw)) / a0;
        b2 = (A * ((A + 1.0f) - (A - 1.0f) * cosw - twoSqrtA)) / a0;
        a1 = (-2.0f * ((A - 1.0f) + (A + 1.0f) * cosw)) / a0;
        a2 = ((A + 1.0f) + (A - 1.0f) * cosw - twoSqrtA) / a0;
    }

    void setHighShelf(float sr, float freq, float gainDb) {
        const float A = std::pow(10.0f, gainDb / 40.0f);
        const float fc = std::max(200.0f, std::min(sr * 0.42f, freq));
        const float w0 = 2.0f * fb::pi * fc / sr;
        const float cosw = std::cos(w0);
        const float alpha = std::sin(w0) * 0.5f * std::sqrt(std::max(0.01f, (A + 1.0f / A) * (1.0f / 0.707f - 1.0f) + 2.0f));
        const float twoSqrtA = 2.0f * std::sqrt(A) * alpha;
        const float a0 = (A + 1.0f) - (A - 1.0f) * cosw + twoSqrtA;
        b0 = (A * ((A + 1.0f) + (A - 1.0f) * cosw + twoSqrtA)) / a0;
        b1 = (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosw)) / a0;
        b2 = (A * ((A + 1.0f) + (A - 1.0f) * cosw - twoSqrtA)) / a0;
        a1 = (2.0f * ((A - 1.0f) - (A + 1.0f) * cosw)) / a0;
        a2 = ((A + 1.0f) - (A - 1.0f) * cosw - twoSqrtA) / a0;
    }
};

// Per-sample exponential parameter smoother (eliminates zipper noise)
struct ParamSmoother {
    float coeff = 0.002f;
    float val = 0.0f;
    void init(float sr, float ms, float initial) {
        val = initial;
        const float sec = std::max(0.0005f, ms * 0.001f);
        coeff = 1.0f - std::exp(-1.0f / (sec * sr));
    }
    inline float process(float target) {
        val += coeff * (target - val);
        return val;
    }
};

// Lightweight 2x oversampler for nonlinear Destruction Mixer (96 kHz anti-aliased)
struct Oversampler2x {
    float prevL = 0.0f, prevR = 0.0f;
    Biquad aaL, aaR;

    void init(float sr) {
        prevL = prevR = 0.0f;
        aaL.reset(); aaR.reset();
        aaL.setLowPass(sr * 2.0f, std::min(21000.0f, sr * 0.44f), 0.7071f);
        aaR.setLowPass(sr * 2.0f, std::min(21000.0f, sr * 0.44f), 0.7071f);
    }

    template <typename Fn>
    inline void processStereo(float inL, float inR, float& outL, float& outR, Fn&& fn) {
        const float midL = 0.5f * (prevL + inL);
        const float midR = 0.5f * (prevR + inR);
        prevL = inL;
        prevR = inR;
        float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
        fn(midL, midR, aL, aR);
        fn(inL, inR, bL, bR);
        (void)aaL.process(aL);
        (void)aaR.process(aR);
        outL = aaL.process(bL);
        outR = aaR.process(bR);
    }
};

// 11-Shape Main LFO (outputs 0..1)
struct MainLfo {
    float phase = 0.0f;
    float shVal = 0.5f, prevSh = 0.5f, optoEnv = 0.0f;
    fb::Random rng{0xA71FA001u};

    void reset() {
        phase = 0.0f;
        shVal = prevSh = 0.5f;
        optoEnv = 0.0f;
        rng.state = 0xA71FA001u;
    }

    float process(float hz, int shape, float sr) {
        const float f = std::max(0.05f, std::min(25.0f, hz));
        phase += f / sr;
        if (phase >= 1.0f) {
            phase -= 1.0f;
            prevSh = shVal;
            shVal = rng.next();
        }
        switch (shape % 11) {
            case 0: return 0.5f + 0.5f * fb::fastSinTurn(phase); // Sine
            case 1: return fb::fastPow2(-phase * 9.377517f);     // Pluck (exp(-6.5*phase))
            case 2: return (phase < 0.5f) ? (phase * 2.0f) : (2.0f - phase * 2.0f); // Triangle
            case 3: return (phase < 0.5f) ? 1.0f : 0.0f;                   // Square
            case 4: {                                                      // Opto (vactrol)
                const float tgt = (phase < 0.45f) ? 1.0f : 0.0f;
                optoEnv += ((tgt > optoEnv) ? 0.008f : 0.0006f) * (tgt - optoEnv);
                return optoEnv;
            }
            case 5: return phase;                                          // Saw Up
            case 6: return 1.0f - phase;                                   // Saw Down
            case 7: {                                                      // 4-Step
                static constexpr float kSeq[4] = {0.15f, 0.85f, 0.45f, 1.0f};
                return kSeq[int(phase * 4.0f) & 3];
            }
            case 8: return shVal;                                          // Sample & Hold
            case 9: return prevSh + (shVal - prevSh) * (0.5f - 0.5f * fb::fastCosTurn(phase * 0.5f)); // Random Smooth
            case 10: {                                                     // Random Clipped
                const float sm = prevSh + (shVal - prevSh) * (0.5f - 0.5f * fb::fastCosTurn(phase * 0.5f));
                return fb::clamp((sm - 0.5f) * 2.2f + 0.5f);
            }
            default: return 0.5f;
        }
    }
};

// 6-Shape Time-Based LFO (outputs bipolar -1..+1 for L and stereo-offset R)
struct TimeLfo {
    float phase = 0.0f;
    float flutterPhase = 0.0f;
    float shL = 0.0f, prevShL = 0.0f;
    float shR = 0.0f, prevShR = 0.0f;
    fb::Random rng{0xB072FA11u};

    void reset() {
        phase = flutterPhase = 0.0f;
        shL = prevShL = shR = prevShR = 0.0f;
        rng.state = 0xB072FA11u;
    }

    void process(float hz, int shape, float sr, float& outL, float& outR) {
        const float f = std::max(0.05f, std::min(12.0f, hz));
        phase += f / sr;
        if (phase >= 1.0f) {
            phase -= 1.0f;
            prevShL = shL; shL = rng.next() * 2.0f - 1.0f;
            prevShR = shR; shR = rng.next() * 2.0f - 1.0f;
        }
        flutterPhase += std::min(16.0f, f * 7.3f + 3.8f) / sr;
        if (flutterPhase >= 1.0f) flutterPhase -= 1.0f;

        const float p2 = phase + 0.25f - ((phase >= 0.75f) ? 1.0f : 0.0f); // 90 deg stereo decorrelation
        switch (shape % 6) {
            case 0: // Sine
                outL = fb::fastSinTurn(phase);
                outR = fb::fastSinTurn(p2);
                break;
            case 1: // Triangle
                outL = (phase < 0.5f) ? (phase * 4.0f - 1.0f) : (3.0f - phase * 4.0f);
                outR = (p2 < 0.5f) ? (p2 * 4.0f - 1.0f) : (3.0f - p2 * 4.0f);
                break;
            case 2: { // Random smooth
                const float t = 0.5f - 0.5f * fb::fastCosTurn(phase * 0.5f);
                outL = prevShL + (shL - prevShL) * t;
                outR = prevShR + (shR - prevShR) * t;
                break;
            }
            case 3: // Wow & Flutter
                outL = 0.70f * fb::fastSinTurn(phase) + 0.30f * fb::fastSinTurn(flutterPhase);
                outR = 0.70f * fb::fastSinTurn(p2)    + 0.30f * fb::fastSinTurn(flutterPhase + 0.190986f);
                break;
            case 4: { // Vinyl Warp (asymmetric off-center record bump)
                const float wL = fb::fastSinTurn(phase);
                const float wR = fb::fastSinTurn(p2);
                outL = 0.65f * wL + 0.35f * (wL * wL * (wL > 0 ? 1.0f : -1.0f));
                outR = 0.65f * wR + 0.35f * (wR * wR * (wR > 0 ? 1.0f : -1.0f));
                break;
            }
            case 5: // Sample & Hold
            default:
                outL = shL;
                outR = shR;
                break;
        }
    }
};

// Compact 24dB/oct 4-Pole Moog Ladder Filter with resonance bass compensation
struct MoogLadder24 {
    float s[4]{};
    float prevOut = 0.0f;
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; prevOut = 0.0f; }

    SIGNAL_WRECK_FAST float process(float x, float cutoffHz, float res01, float selfMod, float sr) {
        const float fm = (selfMod > 0.001f) ? (1.0f + selfMod * prevOut * 0.85f) : 1.0f;
        const float fc = std::max(45.0f, std::min(sr * 0.42f, cutoffHz * std::max(0.25f, fm)));
        const float g = fb::fastOnePoleHz(fc, sr);
        const float q = fb::clamp(res01, 0.0f, 0.95f) * 3.85f;
        // 2x internal oversampling keeps high-Q ladder rock-solid up to 18 kHz
        float y = 0.0f;
        for (int os = 0; os < 2; ++os) {
            const float fbSig = softClip(s[3]);
            const float u = softClip(x - q * fbSig);
            s[0] += g * (u    - s[0]);
            s[1] += g * (s[0] - s[1]);
            s[2] += g * (s[1] - s[2]);
            s[3] += g * (s[2] - s[3]);
            y = s[3];
        }
        prevOut = y;
        // Resonance passband makeup + gentle limiter
        const float makeup = 1.0f + fb::clamp(res01, 0.0f, 0.95f) * 1.25f;
        return softClip(y * makeup * 0.88f) / 0.88f;
    }
};

// Compact SRAM uVerb (PT2399 / Belton-Brick lo-fi diffused reverb with pitch-modulated tail & Freeze)
template <int N>
struct Allpass {
    float buf[N]{};
    int idx = 0;
    void reset() { for (int i = 0; i < N; ++i) buf[i] = 0.0f; idx = 0; }
    float process(float x, float g) {
        const float d = buf[idx];
        const float y = -g * x + d;
        buf[idx] = fb::safe(x + g * y);
        if (++idx >= N) idx = 0;
        return y;
    }
};

struct SramUVerb {
    Allpass<137> apL1;
    Allpass<199> apL2;
    Allpass<163> apR1;
    Allpass<229> apR2;
    static constexpr int kL0 = 641, kL1 = 787, kL2 = 919, kL3 = 1069;
    float d0[kL0]{}, d1[kL1]{}, d2[kL2]{}, d3[kL3]{};
    int w0 = 0, w1 = 0, w2 = 0, w3 = 0;
    float lp0 = 0.0f, lp1 = 0.0f, lp2 = 0.0f, lp3 = 0.0f;
    float srHoldL = 0.0f, srHoldR = 0.0f, srCnt = 0.0f;

    void reset() {
        apL1.reset(); apL2.reset(); apR1.reset(); apR2.reset();
        for (int i = 0; i < kL0; ++i) d0[i] = 0.0f;
        for (int i = 0; i < kL1; ++i) d1[i] = 0.0f;
        for (int i = 0; i < kL2; ++i) d2[i] = 0.0f;
        for (int i = 0; i < kL3; ++i) d3[i] = 0.0f;
        w0 = w1 = w2 = w3 = 0;
        lp0 = lp1 = lp2 = lp3 = 0.0f;
        srHoldL = srHoldR = srCnt = 0.0f;
    }

    SIGNAL_WRECK_FAST void process(float inL, float inR, float decay, float diffusion, float sat,
                 float modL, float modR, float modDepth, float srrStep, bool freeze,
                 float& outL, float& outR) {
        // Optional console-style lo-res downsampling inside uVerb (driven by Bandwidth switch)
        float xL = inL, xR = inR;
        if (srrStep > 1.05f) {
            srCnt += 1.0f;
            if (srCnt >= srrStep) {
                srCnt -= srrStep;
                srHoldL = inL;
                srHoldR = inR;
            }
            xL = srHoldL;
            xR = srHoldR;
        }
        const float feed = freeze ? 0.0f : 1.0f;
        const float diffG = 0.35f + 0.32f * fb::clamp(diffusion);
        const float drv = 1.0f + sat * 2.4f;
        const float fL = apL2.process(apL1.process(softClip(xL * drv) * feed, diffG), diffG * 0.92f);
        const float fR = apR2.process(apR1.process(softClip(xR * drv) * feed, diffG), diffG * 0.90f);

        const float exL = modL * (1.2f + modDepth * 8.5f);
        const float exR = modR * (1.2f + modDepth * 8.5f);
        const float r0 = readLinearMono(d0, kL0, float(w0) - float(kL0 - 14) + exL);
        const float r1 = readLinearMono(d1, kL1, float(w1) - float(kL1 - 14) - exR);
        const float r2 = readLinearMono(d2, kL2, float(w2) - float(kL2 - 14) + exR * 0.7f);
        const float r3 = readLinearMono(d3, kL3, float(w3) - float(kL3 - 14) - exL * 0.8f);

        const float h0 = 0.5f * ( r0 + r1 + r2 + r3);
        const float h1 = 0.5f * ( r0 - r1 + r2 - r3);
        const float h2 = 0.5f * ( r0 + r1 - r2 - r3);
        const float h3 = 0.5f * ( r0 - r1 - r2 + r3);

        const float fbVal = freeze ? 0.9985f : std::min(0.95f, 0.30f + decay * 0.64f);
        const float damp  = freeze ? 0.10f   : (0.42f - 0.20f * fb::clamp(diffusion));

        lp0 += (h0 - lp0) * (1.0f - damp);
        lp1 += (h1 - lp1) * (1.0f - damp);
        lp2 += (h2 - lp2) * (1.0f - damp);
        lp3 += (h3 - lp3) * (1.0f - damp);

        d0[w0] = fb::safe(softClip(lp0 * fbVal + fL * 0.50f));
        d1[w1] = fb::safe(softClip(lp1 * fbVal + fR * 0.50f));
        d2[w2] = fb::safe(softClip(lp2 * fbVal - fL * 0.38f));
        d3[w3] = fb::safe(softClip(lp3 * fbVal + fR * 0.38f));

        if (++w0 >= kL0) w0 = 0;
        if (++w1 >= kL1) w1 = 0;
        if (++w2 >= kL2) w2 = 0;
        if (++w3 >= kL3) w3 = 0;

        outL = 0.62f * (r0 + r2);
        outR = 0.62f * (r1 + r3);
    }
};

} // namespace detail

struct Engine {
    // External SDRAM pointers
    float* glitchBuf = nullptr; // kGlitchMaxFrames * 2
    float* timeBuf   = nullptr; // kTimeMaxFrames * 2
    float sr = 48000.0f;

    // 1. Compressor state
    float compEnv = 0.0f;

    // 2. 2-State SignalWreckGlitch state
    enum GlitchState { GLITCH_ARMED = 0, GLITCH_RECORDING = 1, GLITCH_LOOPING = 2 };
    int glitchState = GLITCH_ARMED;
    int glitchWrite = 0;
    int glitchRecLen = 4800;
    float glitchRead = 0.0f;
    float glitchEnv = 0.0f;
    float glitchBrake = 1.0f;
    float glitchHeldL = 0.0f, glitchHeldR = 0.0f;
    uint32_t glitchStepCnt = 0;

    // 3. Old Gear 13-Curve EQ
    detail::Biquad ogHp[2], ogLp[2], ogMid[2];
    int lastOgCurve = -1;
    float lastOgLow = -1.0f, lastOgHigh = -1.0f;
    float ogGain = 1.0f;

    // 4. 2x Oversampled Destruction Mixer
    detail::Oversampler2x os2x;
    float ringPhase = 0.0f;
    float hilbL = 0.0f, hilbR = 0.0f;
    float slewL = 0.0f, slewR = 0.0f;
    float srHoldL = 0.0f, srHoldR = 0.0f, srCounter = 0.0f;

    // 5. Signal Failure Gate
    detail::Biquad failBp;
    float failGate = 1.0f, failTarget = 1.0f;
    int failHoldCnt = 0;

    // 6. Ladder Filter L/R
    detail::MoogLadder24 ladderL, ladderR;

    // 7. Time-Based Engine (Tape / Dual / Chorus / Flange / VinylWarp / uVerb / ThruZero)
    int timeWrite = 0;
    float crinkleEnv = 1.0f;
    detail::Biquad timeLpL, timeLpR, timeHpL, timeHpR;
    detail::SramUVerb uverb;
    float needleSkipOffset = 0.0f;
    float needleThumpEnv = 0.0f;
    float vinylBrakeOffset = 0.0f;
    float freezeBlend = 0.0f;

    // 8. Vinyl & Dynamic Per-Engine Noise Generator
    detail::Biquad popBpL, popBpR, tickHpL, tickHpR, warmLp, warmBodyBp, rumbleLp;
    float humPhase = 0.0f;
    float pinkB0 = 0.0f, pinkB1 = 0.0f, pinkB2 = 0.0f;
    float redState = 0.0f;
    float degHold = 0.0f, degPhase = 0.0f, degLpState = 0.0f;
    float platterPhase = 0.0f, prevPlatterPhase = 0.0f;
    float vinylDustBurst = 0.35f, vinylDustTarget = 0.35f;
    int vinylDustHold = 0;
    float popEnvL = 0.0f, popEnvR = 0.0f;
    float popPolL = 1.0f, popPolR = 1.0f;
    float scratchEnv = 0.0f, scratchTone = 0.0f;
    float noiseDuckEnv = 0.0f;
    float noiseDrift = 0.65f, noiseDriftTarget = 0.65f;
    int noiseDriftHold = 0;
    float noiseStutterGate = 1.0f, noiseStutterTarget = 1.0f;
    int noiseStutterCnt = 0;

    // 9. Master 3-Band EQ
    detail::Biquad eqBass[2], eqMid[2], eqTreb[2];
    float lastEqB = -99.0f, lastEqM = -99.0f, lastEqT = -99.0f;
    bool eqActive = false;
    uint32_t uverbSub = 0;

    // 10. LFOs, Envelope Follower Matrix & Smoothers
    detail::MainLfo mainLfo;
    detail::TimeLfo timeLfo;
    float envMatState = 0.0f;
    detail::ParamSmoother smLadderHz, smTimeMs, smMix, smLevel;
    fb::Random rng{0xA7F15011u};

    // 11. Extended Hall-of-Fame Engine States (Storybook, Meteore, Randomatic/Loris/TapeT, Falma, Bitrman)
    float combBufL[1024]{}, combBufR[1024]{};
    int combWrite = 0;
    float phApL[4]{}, phApR[4]{}, phFbL = 0.0f, phFbR = 0.0f;
    detail::Biquad sbDarkLpL, sbDarkLpR, metToneL, metToneR, phonoNotchL, phonoNotchR;
    int lastMetBright = -1;
    float sbWowPhase = 0.0f, sbFlutPhase = 0.0f;
    float sbSlipEnv = 0.0f, sbDustLp = 0.0f;
    int sbSlipCnt = 0;
    float parkedLfoL = 0.0f, parkedLfoR = 0.0f;
    float lorisFastMs = 24.0f;
    // Pladask Falma asynchronous stereo random FM & AM oscillators
    float falmaFmL = 0.0f, falmaFmTgtL = 0.0f, falmaFmR = 0.0f, falmaFmTgtR = 0.0f;
    float falmaAmL = 1.0f, falmaAmTgtL = 1.0f, falmaAmR = 1.0f, falmaAmTgtR = 1.0f;
    int falmaFmCntL = 0, falmaFmCntR = 0, falmaAmCntL = 0, falmaAmCntR = 0;
    // Caroline Meteore Rhythmic Pre-Delay Nudge ("Vary Warble" — Steady/Env/Euclidean/Random)
    float metNudgeMs = 0.0f, metNudgeTgtMs = 0.0f;
    float metClkPhase = 0.0f, metRandWait = 0.0f;
    int metStepIdx = 0;
    float metEnvPrev = 0.0f;
    int metEnvCooldown = 0;

    void init(float* sdram, size_t totalFloats, float sampleRate) {
        sr = (sampleRate > 8000.0f) ? sampleRate : 48000.0f;
        if (sdram && totalFloats >= kTotalFloats) {
            glitchBuf = sdram;
            timeBuf   = sdram + kGlitchMaxFrames * 2;
            for (size_t i = 0; i < kTotalFloats; ++i) sdram[i] = 0.0f;
        }
        compEnv = 0.0f;
        glitchState = GLITCH_ARMED;
        glitchWrite = 0;
        glitchRecLen = int(sr * 0.25f);
        glitchRead = 0.0f;
        glitchEnv = 0.0f;
        glitchBrake = 1.0f;
        glitchHeldL = glitchHeldR = 0.0f;
        glitchStepCnt = 0;

        for (int c = 0; c < 2; ++c) {
            ogHp[c].reset(); ogLp[c].reset(); ogMid[c].reset();
            eqBass[c].reset(); eqMid[c].reset(); eqTreb[c].reset();
        }
        lastOgCurve = -1; lastOgLow = lastOgHigh = -1.0f; ogGain = 1.0f;
        lastEqB = lastEqM = lastEqT = -99.0f;

        os2x.init(sr);
        ringPhase = 0.0f; hilbL = hilbR = 0.0f; slewL = slewR = 0.0f;
        srHoldL = srHoldR = srCounter = 0.0f;

        failBp.reset(); failBp.setBandPass(sr, 1150.0f, 1.6f);
        failGate = failTarget = 1.0f; failHoldCnt = 0;

        ladderL.reset(); ladderR.reset();
        timeWrite = 0; crinkleEnv = 1.0f; needleSkipOffset = 0.0f;
        needleThumpEnv = 0.0f; vinylBrakeOffset = 0.0f; freezeBlend = 0.0f;
        timeLpL.reset(); timeLpR.reset(); timeHpL.reset(); timeHpR.reset();
        timeLpL.setLowPass(sr, 6500.0f, 0.707f);
        timeLpR.setLowPass(sr, 6500.0f, 0.707f);
        timeHpL.setHighPass(sr, 110.0f, 0.707f);
        timeHpR.setHighPass(sr, 110.0f, 0.707f);
        uverb.reset();

        popBpL.reset(); popBpR.reset(); tickHpL.reset(); tickHpR.reset();
        warmLp.reset(); warmBodyBp.reset(); rumbleLp.reset();
        popBpL.setBandPass(sr, 1380.0f, 2.2f);
        popBpR.setBandPass(sr, 1620.0f, 2.2f);
        tickHpL.setHighPass(sr, 3400.0f, 0.85f);
        tickHpR.setHighPass(sr, 3850.0f, 0.85f);
        // Dark velvety tape/vinyl patina — rolls off harsh 2-12 kHz hiss, keeps warm low-mid body
        warmLp.setLowPass(sr, 760.0f, 0.90f);
        warmBodyBp.setBandPass(sr, 340.0f, 1.05f);
        rumbleLp.setLowPass(sr, 55.0f, 0.85f);
        humPhase = 0.0f; pinkB0 = pinkB1 = pinkB2 = 0.0f; redState = 0.0f;
        degHold = degPhase = degLpState = 0.0f;
        platterPhase = 0.0f; prevPlatterPhase = 0.0f;
        vinylDustBurst = vinylDustTarget = 0.35f; vinylDustHold = 0;
        popEnvL = popEnvR = 0.0f; popPolL = popPolR = 1.0f;
        scratchEnv = scratchTone = 0.0f;
        noiseDuckEnv = 0.0f;
        noiseDrift = noiseDriftTarget = 0.65f; noiseDriftHold = 0;
        noiseStutterGate = noiseStutterTarget = 1.0f; noiseStutterCnt = 0;

        mainLfo.reset();
        timeLfo.reset();
        envMatState = 0.0f;
        smLadderHz.init(sr, 10.0f, 12000.0f);
        smTimeMs.init(sr, 22.0f, 40.0f);
        smMix.init(sr, 8.0f, 0.75f);
        smLevel.init(sr, 8.0f, 1.0f);
        rng.state = 0xA7F15011u;

        // Extended Hall-of-Fame engine states
        for (int i = 0; i < 1024; ++i) { combBufL[i] = 0.0f; combBufR[i] = 0.0f; }
        combWrite = 0;
        for (int i = 0; i < 4; ++i) { phApL[i] = 0.0f; phApR[i] = 0.0f; }
        phFbL = phFbR = 0.0f;
        sbDarkLpL.reset(); sbDarkLpR.reset();
        sbDarkLpL.setLowPass(sr, 2600.0f, 0.72f);
        sbDarkLpR.setLowPass(sr, 2600.0f, 0.72f);
        metToneL.reset(); metToneR.reset(); lastMetBright = -1;
        phonoNotchL.reset(); phonoNotchR.reset();
        phonoNotchL.setPeaking(sr, 1650.0f, 3.2f, 8.5f);
        phonoNotchR.setPeaking(sr, 1650.0f, 3.2f, 8.5f);
        sbWowPhase = 0.0f; sbFlutPhase = 0.25f;
        sbSlipEnv = 0.0f; sbDustLp = 0.0f; sbSlipCnt = int(sr * 3.5f);
        parkedLfoL = parkedLfoR = 0.0f;
        lorisFastMs = 24.0f;
        falmaFmL = falmaFmTgtL = falmaFmR = falmaFmTgtR = 0.0f;
        falmaAmL = falmaAmTgtL = falmaAmR = falmaAmTgtR = 1.0f;
        falmaFmCntL = falmaFmCntR = falmaAmCntL = falmaAmCntR = 0;
        metNudgeMs = metNudgeTgtMs = 0.0f;
        metClkPhase = 0.0f; metRandWait = 0.45f;
        metStepIdx = 0; metEnvPrev = 0.0f; metEnvCooldown = 0;
    }

    int getGlitchLedState() const { return glitchState; }

    void updateOldGear(int curve, float userLow, float userHigh, float gainDb) {
        if (curve == lastOgCurve && std::fabs(userLow - lastOgLow) < 2.0f && std::fabs(userHigh - lastOgHigh) < 20.0f) {
            ogGain = fb::fastDbToLin(gainDb);
            return;
        }
        lastOgCurve = curve; lastOgLow = userLow; lastOgHigh = userHigh;
        struct Spec { float hp, lp, pkHz, pkQ, pkDb; };
        static constexpr Spec kCurves[13] = {
            {  20.0f, 20000.0f, 1000.0f, 1.0f,  0.0f }, // 0: Graphic/Flat
            { 140.0f,  4800.0f, 1200.0f, 1.8f,  5.5f }, // 1: Portable Amp
            { 280.0f,  3100.0f, 1500.0f, 2.3f,  7.5f }, // 2: Victrola
            { 220.0f,  4200.0f, 1850.0f, 2.0f,  6.5f }, // 3: Clock Radio
            { 480.0f,  3400.0f, 1400.0f, 3.0f,  9.0f }, // 4: Bullhorn
            { 420.0f,  2600.0f, 1150.0f, 2.6f,  7.5f }, // 5: Antique Phone
            { 320.0f,  3400.0f, 1900.0f, 2.1f,  5.5f }, // 6: Cell Phone
            { 380.0f,  2900.0f, 1600.0f, 2.4f,  7.0f }, // 7: Intercom
            {  20.0f, 20000.0f, 1000.0f, 0.7f,  0.0f }, // 8: Full Range
            {  95.0f,  6500.0f,  800.0f, 1.2f,  2.5f }, // 9: Range Limit 1
            { 180.0f,  4500.0f, 1100.0f, 1.4f,  3.5f }, // 10: Range Limit 2
            { 300.0f,  3200.0f, 1400.0f, 1.6f,  4.5f }, // 11: Range Limit 3
            { 250.0f,  2800.0f,  950.0f, 2.2f,  6.5f }  // 12: Old Time Radio
        };
        const Spec& c = kCurves[(curve % 13 + 13) % 13];
        const float hp = std::max(c.hp, userLow);
        const float lp = std::min(c.lp, userHigh);
        for (int ch = 0; ch < 2; ++ch) {
            ogHp[ch].setHighPass(sr, hp, 0.80f);
            ogLp[ch].setLowPass(sr, lp, 0.80f);
            ogMid[ch].setPeaking(sr, c.pkHz, c.pkQ, c.pkDb);
        }
        ogGain = std::pow(10.0f, gainDb / 20.0f);
    }

    void updateMasterEq(float bassDb, float midDb, float trebDb) {
        if (std::fabs(bassDb - lastEqB) < 0.1f && std::fabs(midDb - lastEqM) < 0.1f && std::fabs(trebDb - lastEqT) < 0.1f) {
            return;
        }
        lastEqB = bassDb; lastEqM = midDb; lastEqT = trebDb;
        eqActive = (std::fabs(bassDb) >= 0.05f || std::fabs(midDb) >= 0.05f || std::fabs(trebDb) >= 0.05f);
        if (!eqActive) return;
        for (int ch = 0; ch < 2; ++ch) {
            eqBass[ch].setLowShelf(sr, 110.0f, bassDb);
            eqMid[ch].setPeaking(sr, 950.0f, 0.9f, midDb);
            eqTreb[ch].setHighShelf(sr, 3600.0f, trebDb);
        }
    }

    static float shapeDistortion(float x, int type, float drive) {
        const float g = 1.0f + drive * 16.0f;
        const float xg = x * g;
        float y = xg;
        switch (type & 15) {
            case 0:  y = std::max(-1.0f, std::min(1.0f, xg)); break;                               // Digital Clip
            case 1:  y = fb::fastTanh(xg); break;                                                   // Overdrive
            case 2:  y = (xg > 0.0f) ? fb::fastTanh(xg * 1.4f) : fb::fastTanh(xg * 0.65f); break;   // Asymmetric
            case 3:  y = std::max(-0.6f, std::min(0.6f, xg)) * 1.6f; break;                         // Hard Clip
            case 4:  y = xg / (1.0f + std::fabs(xg)); break;                                        // Diode
            case 5:  y = fb::fastSinRad(std::max(-1.57f, std::min(1.57f, xg * 0.8f))); break;       // Smooth Diode
            case 6:  y = (std::fabs(x) < 0.035f) ? 0.0f : fb::fastTanh(xg); break;                  // Gated
            case 7:  y = fb::fastTanh(std::fabs(xg) * 1.4f) - 0.35f * fb::fastTanh(xg); break;      // Octave
            case 8:  y = fb::fastSinRad(std::fabs(xg)); break;                                      // Smooth Octave
            case 9:  y = fb::fastSinRad(xg * 1.4f); break;                                          // Fold
            case 10: y = fb::fastSinRad(fb::fastSinRad(xg * 1.8f) * 2.2f); break;                   // Extra Fold
            case 11: y = fb::fastSinRad(std::fabs(xg) * 2.0f); break;                               // Fold Octave
            case 12: y = (std::fabs(xg) / (1.0f + std::fabs(xg))) * 1.4f - 0.35f; break;            // Diode Octave
            case 13: y = 0.7f * fb::fastSinRad(xg) + 0.45f * fb::fastSinRad(std::fabs(xg) * 2.0f); break; // Fold + Smooth Oct
            case 14: y = (std::fabs(x) < 0.035f) ? 0.0f : (std::fabs(xg) / (1.0f + std::fabs(xg))); break; // Gate+Diode+Oct
            case 15: y = (std::fabs(x) < 0.035f) ? 0.0f : fb::fastSinRad(std::fabs(xg) * 2.2f); break; // Gate+Fold+Oct
            default: y = fb::fastTanh(xg); break;
        }
        // Level-match overdrive so quiet input doesn't jump +18 dB when drive rises
        const float norm = 1.0f / (1.0f + 0.29112f * fb::fastLog2(g));
        return y * norm;
    }

    static float quantizeBits(float x, int mode, int intensity) {
        // Pre-gain into 16-bit quantizer so normal guitar levels (~0.06-0.25) stay cleanly in the
        // quantized steps instead of falling under the LSB floor, then scale back down.
        constexpr float kPre = 3.5f;
        const float clamped = std::max(-1.0f, std::min(1.0f, x * kPre));
        if (mode == 3) {
            if (std::fabs(clamped) < 0.025f) return 0.0f;
            return ((clamped >= 0.0f) ? 0.42f : -0.42f) / kPre * 1.4f;
        }
        int16_t s = int16_t(clamped * 32767.0f);
        const int shift = std::max(1, std::min(13, intensity + 3));
        if (mode == 0 || mode == 2) {
            const uint16_t mask = uint16_t(0xFFFFu << shift);
            s = int16_t(uint16_t(s) & mask);
        } else {
            const int keep = std::max(2, 16 - std::min(10, intensity));
            const uint16_t wrapMask = uint16_t((1u << keep) - 1u);
            s = int16_t((uint16_t(s) & wrapMask) << (16 - keep));
        }
        return (float(s) / 32767.0f) / kPre;
    }

    float computeGlitchSpeed(const DeepPreset& p, float lfoVal, float envVal) const {
        float norm = 0.5f;
        bool quantize = true;
        switch (p.glitchShiftMode % 6) {
            case 0: norm = 0.5f; quantize = false; break;                                   // Static
            case 1: norm = float((glitchStepCnt * 29u + 7u) % 100u) * 0.01f; break;         // Random Step
            case 2: norm = lfoVal; quantize = true; break;                                  // LFO -> Pattern
            case 3: norm = lfoVal; quantize = false; break;                                 // LFO -> Continuous
            case 4: norm = envVal; quantize = true; break;                                  // Env -> Pattern
            case 5: norm = envVal; quantize = false; break;                                 // Env -> Continuous
        }
        const float rawSemi = p.glitchPitchMin + norm * (p.glitchPitchMax - p.glitchPitchMin);
        if (!quantize) return fb::fastPow2(rawSemi / 12.0f);

        const int octave = int(std::floor(rawSemi / 12.0f));
        const int note = (int(std::round(rawSemi)) % 12 + 12) % 12;
        static constexpr int kScales[8][12] = {
            {0,0,0,0,0,0,12,12,12,12,12,12},       // 0: Octaves
            {0,0,0,0,7,7,7,7,12,12,12,12},         // 1: Octaves & Fifths
            {0,0,4,4,4,4,7,7,7,7,12,12},           // 2: Major Triad
            {0,0,3,3,3,3,7,7,7,7,12,12},           // 3: Minor Triad
            {0,0,2,2,4,5,5,7,7,9,11,12},           // 4: Major Scale
            {0,0,2,3,3,5,5,7,8,8,10,12},           // 5: Minor b7
            {0,1,2,3,4,5,6,7,8,9,10,11},           // 6: Chromatic
            {0,0,3,3,5,5,7,7,10,10,12,12}          // 7: Pentatonic
        };
        const float qSemi = float(octave * 12 + kScales[p.glitchPattern & 7][note]);
        return fb::fastPow2(qSemi / 12.0f);
    }

    inline void processCompressor(float& l, float& r, const DeepPreset& p) {
        if (p.compAmount <= 0.01f) return;
        const float peak = std::max(std::fabs(l), std::fabs(r));
        const float atk = 0.004f + p.compSpeed * 0.06f;
        const float rel = 0.00018f + p.compSpeed * 0.0025f;
        compEnv += ((peak > compEnv) ? atk : rel) * (peak - compEnv);
        const float thresh = 0.42f - p.compAmount * 0.34f; // 0.42 down to 0.08
        const float ratio = 1.0f + p.compAmount * 7.0f;
        float gain = 1.0f;
        if (compEnv > thresh && compEnv > 1e-5f) {
            const float over = compEnv / thresh;
            gain = fb::fastPow(over, (1.0f / ratio) - 1.0f);
        }
        const float makeup = 1.0f + p.compAmount * 0.65f + p.compMakeup * 0.85f;
        l = detail::softClip(l * gain * makeup);
        r = detail::softClip(r * gain * makeup);
    }

    void process(float inL, float inR, const DeepPreset& p, const RuntimeActions& act, float& outL, float& outR) {
        if (!glitchBuf || !timeBuf) { outL = inL; outR = inR; return; }

        // Update block-slow filter coefficients when changed
        updateOldGear(p.oldGearCurve, p.oldGearLowCut, p.oldGearHighCut, p.oldGearGainDb);
        updateMasterEq(p.eqBassDb, p.eqMidDb, p.eqTrebleDb);

        // --- 0. 18-Target Bipolar Envelope Follower Matrix ---
        const float inPeak = std::min(1.0f, std::max(std::fabs(inL), std::fabs(inR)) * (0.6f + p.envSensitivity * 4.5f));
        const float eAtk = 0.004f + p.envSpeed * 0.07f;
        const float eRel = 0.00018f + p.envSpeed * 0.0035f;
        envMatState += ((inPeak > envMatState) ? eAtk : eRel) * (inPeak - envMatState);
        float envShaped = envMatState;
        if (p.envCurve == 0) envShaped = std::sqrt(envMatState);
        else if (p.envCurve == 2) envShaped = envMatState * envMatState;

        float em[kEnvTargets];
        for (int i = 0; i < kEnvTargets; ++i) em[i] = envShaped * p.envDest[i];

        // --- Tap Tempo subdivision ---
        static constexpr float kSubdiv[3] = {1.0f, 0.75f, 0.5f};
        const float tapSec = act.tapSeconds * kSubdiv[act.clockSubdiv % 3];

        // --- Advance Main LFO (11 shapes) & Time LFO (6 shapes) ---
        float mainHz = act.hasTapTempo ? (1.0f / std::max(0.05f, tapSec)) : p.mainLfoRate;
        mainHz = std::max(0.05f, std::min(25.0f, mainHz * (1.0f + em[ENV_MAIN_LFO_RATE] * 1.5f)));
        const float mainLfoVal = mainLfo.process(mainHz, p.mainLfoShape, sr);

        float timeHz = p.timeLfoRate * (1.0f + em[ENV_TIME_LFO_RATE] * 1.5f);
        if (p.engineMode == MODE_VINYL && p.timeType == 4) {
            static constexpr float kRpmHz[4] = {16.6f / 60.0f, 33.3f / 60.0f, 45.0f / 60.0f, 78.0f / 60.0f};
            timeHz = std::max(0.15f, kRpmHz[p.vinylRpm & 3] * (0.5f + p.timeLfoRate * 0.9f));
        }
        float tLfoL = 0.0f, tLfoR = 0.0f;
        // Ezhi & Aka Tape T: Main LFO cross-modulates Time LFO speed in Randomatic when trem/dropouts active
        if (p.engineMode == MODE_RANDOMATIC && (p.tremoloDepth > 0.08f || p.failDropouts > 0.08f)) {
            timeHz = std::max(0.05f, std::min(16.0f, timeHz * (0.40f + 1.30f * mainLfoVal)));
        }
        timeLfo.process(timeHz, p.timeLfoShape, sr, tLfoL, tLfoR);
        // Alexander Super Neo-Matic "Park LFO" on Page 1 Right Tap
        if (p.engineMode == MODE_RANDOMATIC && act.optionToggle) {
            tLfoL = parkedLfoL;
            tLfoR = parkedLfoR;
        } else {
            parkedLfoL = tLfoL;
            parkedLfoR = tLfoR;
        }

        // Pladask Elektrisk Falma: Asynchronous stereo recursive random FM & AM oscillators (scaled by CLK!)
        if (p.engineMode == MODE_FALMA) {
            const float clkNorm = fb::clamp((p.sampleRateHz - 2000.0f) / 42000.0f, 0.12f, 1.0f);
            const float fmRate = std::max(0.15f, timeHz * (0.35f + 0.85f * clkNorm));
            const float amRate = std::max(0.25f, mainHz);
            auto stepRand = [&](float& val, float& tgt, int& cnt, float rateHz, float lo, float hi, float slewScale) {
                if (--cnt <= 0) {
                    const float baseSamp = sr / std::max(0.12f, rateHz);
                    cnt = std::max(32, int(baseSamp * (0.35f + 1.30f * rng.next())));
                    tgt = lo + (hi - lo) * rng.next();
                }
                const float alpha = std::min(0.25f, (rateHz * slewScale) / sr);
                val += alpha * (tgt - val);
            };
            stepRand(falmaFmL, falmaFmTgtL, falmaFmCntL, fmRate, -1.0f, 1.0f, 4.5f);
            stepRand(falmaFmR, falmaFmTgtR, falmaFmCntR, fmRate * 1.09f, -1.0f, 1.0f, 4.5f);
            stepRand(falmaAmL, falmaAmTgtL, falmaAmCntL, amRate, 0.0f, 1.0f, 9.0f);
            stepRand(falmaAmR, falmaAmTgtR, falmaAmCntR, amRate * 1.13f, 0.0f, 1.0f, 9.0f);
            tLfoL = falmaFmL;
            tLfoR = falmaFmR;
        }

        float sigL = inL;
        float sigR = inR;

        // --- 1. Pre-Compressor (when compLocation == 0) ---
        if (p.compLocation == 0) processCompressor(sigL, sigR, p);

        // --- 2. 2-State SignalWreckGlitch Engine ---
        if (act.glitchRearmPulse) {
            glitchState = GLITCH_ARMED;
            glitchWrite = 0;
            glitchRead = 0.0f;
        }
        const float effGlitchMix = fb::clamp(p.glitchMix + em[ENV_GLITCH_MIX] * 0.6f);
        if (p.glitchEnabled && effGlitchMix > 0.005f) {
            const float gPeak = std::max(std::fabs(sigL), std::fabs(sigR));
            glitchEnv += ((gPeak > glitchEnv) ? 0.04f : 0.0004f) * (gPeak - glitchEnv);

            static constexpr float kLenSec[4] = {2.4f, 1.2f, 0.6f, 0.3f};
            static constexpr int   kDecim[4]  = {16, 8, 4, 2};
            const int rm = p.glitchRateMode & 3;
            const int maxLoop = std::min(int(kGlitchMaxFrames - 4), int(sr * kLenSec[rm]));
            const int decStep = kDecim[rm];

            float gOutL = sigL, gOutR = sigR;
            // If user holds Option on Glitch while armed, immediately capture & brake!
            if (p.engineMode == MODE_GLITCH && (act.optionHold || act.page2Freeze) && glitchState == GLITCH_ARMED) {
                glitchState = GLITCH_LOOPING;
                if (glitchRecLen < 256) glitchRecLen = int(sr * 0.25f);
            }
            if (glitchState == GLITCH_ARMED) {
                if ((p.glitchHoldMode != 0 && glitchEnv > p.glitchThreshUp) || (p.glitchHoldMode == 1 && mainLfoVal > 0.7f)) {
                    glitchState = GLITCH_RECORDING;
                    glitchWrite = 0;
                }
            } else if (glitchState == GLITCH_RECORDING) {
                if ((glitchWrite % decStep) == 0) {
                    glitchHeldL = sigL;
                    glitchHeldR = sigR;
                }
                glitchBuf[glitchWrite * 2]     = glitchHeldL;
                glitchBuf[glitchWrite * 2 + 1] = glitchHeldR;
                ++glitchWrite;
                if ((glitchEnv < p.glitchThreshDn && glitchWrite > int(sr * 0.045f)) || glitchWrite >= maxLoop) {
                    glitchRecLen = std::max(256, glitchWrite);
                    glitchRead = 0.0f;
                    glitchState = GLITCH_LOOPING;
                }
            } else {
                // LOOPING state: re-trigger on loud fresh transient in Auto-Hold Env 2
                if (p.glitchHoldMode == 3 && !act.optionHold && !act.page2Freeze && glitchEnv > p.glitchThreshUp * 1.35f && glitchRead > float(glitchRecLen) * 0.45f) {
                    glitchState = GLITCH_RECORDING;
                    glitchWrite = 0;
                } else {
                    const float targetBrake = ((act.optionHold || act.page2Freeze) && p.engineMode == MODE_GLITCH) ? 0.0f : 1.0f;
                    glitchBrake += 0.0018f * (targetBrake - glitchBrake);
                    const float speed = computeGlitchSpeed(p, mainLfoVal, envShaped) * glitchBrake;
                    float rL = 0.0f, rR = 0.0f;
                    detail::readLinearStereo(glitchBuf, glitchRecLen, glitchRead, rL, rR);

                    const float fade = std::min(360.0f, float(glitchRecLen) * 0.12f);
                    float win = 1.0f;
                    if (glitchRead < fade) win = glitchRead / std::max(1.0f, fade);
                    else if (glitchRead > float(glitchRecLen) - fade) win = (float(glitchRecLen) - glitchRead) / std::max(1.0f, fade);
                    gOutL = rL * fb::clamp(win);
                    gOutR = rR * fb::clamp(win);

                    glitchRead += speed;
                    if (glitchRead >= float(glitchRecLen)) {
                        glitchRead -= float(glitchRecLen);
                        ++glitchStepCnt;
                    }
                }
            }
            sigL = sigL * (1.0f - effGlitchMix) + gOutL * effGlitchMix;
            sigR = sigR * (1.0f - effGlitchMix) + gOutR * effGlitchMix;
        }

        // --- 3. Old Gear 13-Curve EQ & Voicing ---
        if (p.oldGearCurve != 8 || p.oldGearLowCut > 25.0f || p.oldGearHighCut < 19000.0f || std::fabs(p.oldGearGainDb) > 0.2f) {
            sigL = ogMid[0].process(ogLp[0].process(ogHp[0].process(sigL))) * ogGain;
            sigR = ogMid[1].process(ogLp[1].process(ogHp[1].process(sigR))) * ogGain;
        }

        // --- 4. 2x Oversampled Destruction Mixer (Ring/SSB/Alesis-FM/Comb + 16-Curve Dist + 4-Mode Bit Mask + SRR) ---
        const bool crushSlam   = (p.engineMode == MODE_CRUSH && act.optionHold);
        const bool falmaMelt   = (p.engineMode == MODE_FALMA && act.optionHold);
        const bool bitrmanHold = (p.engineMode == MODE_BITRMAN && act.optionHold);
        // Alesis Bitrman Right Tap cycles live Bitrness flavor (0=preset, 1=FM, 2=Comb, 3=Decimator, 4=Ring)
        int effRingMode = p.ringMode;
        float bmRingBoost = 0.0f, bmSrForce = 0.0f;
        if (p.engineMode == MODE_BITRMAN && act.optionStep > 0) {
            if (act.optionStep == 1)      { effRingMode = 3; bmRingBoost = 0.78f; } // Audio-Rate FM
            else if (act.optionStep == 2) { effRingMode = 4; bmRingBoost = 0.82f; } // Resonant Comb
            else if (act.optionStep == 3) { effRingMode = 0; bmSrForce = 1.0f;    } // Decimator
            else if (act.optionStep == 4) { effRingMode = 0; bmRingBoost = 0.78f; } // Ring Mod
        }

        const float effRingMix  = std::max(bmRingBoost, fb::clamp(p.ringMix + em[ENV_RING_LVL] * 0.5f + (bitrmanHold ? 0.30f : 0.0f)));
        const float effRingHz   = std::max(20.0f, std::min(4500.0f, p.ringFreq * (1.0f + em[ENV_RING_PITCH] * 1.2f)));
        // On Caroline Meteore, Attack overdrive lives INSIDE the reverb tank send so dry stays clean analog!
        const bool meteoreDryKeep = (p.engineMode == MODE_METEORE && p.timeType == 9);
        const float effDistDrv  = meteoreDryKeep ? 0.0f : fb::clamp(p.distDrive + em[ENV_DIST_DRIVE] * 0.6f + ((crushSlam || bitrmanHold) ? 0.35f : 0.0f));
        const float effDistMix  = meteoreDryKeep ? 0.0f : fb::clamp(p.distMix + em[ENV_DIST_LVL] * 0.5f + ((crushSlam || bitrmanHold) ? 0.40f : 0.0f));
        const int   effQuantInt = crushSlam ? std::max(8, p.quantIntensity) : (falmaMelt ? std::max(6, p.quantIntensity) : p.quantIntensity);
        const float effQuantMix = crushSlam ? 1.0f : fb::clamp(p.quantMix + em[ENV_QUANTIZER_LVL] * 0.5f + (falmaMelt ? 0.65f : 0.0f));
        const float effSrHz     = crushSlam ? 1600.0f : (falmaMelt ? 2200.0f : ((bmSrForce > 0.5f || bitrmanHold) ? std::min(p.sampleRateHz, 3400.0f) : std::max(500.0f, std::min(sr, p.sampleRateHz * (1.0f + em[ENV_SAMPLE_RATE_HZ] * 0.8f)))));
        const float effSrMix    = (crushSlam || falmaMelt || bmSrForce > 0.5f) ? 1.0f : fb::clamp(p.sampleRateMix + em[ENV_SAMPLE_RATE_LVL] * 0.5f + (bitrmanHold ? 0.45f : 0.0f));

        if (effRingMix > 0.002f || effDistMix > 0.002f || effQuantMix > 0.002f || effSrMix > 0.002f) {
            const float dryBusL = sigL, dryBusR = sigR;
            const float dsRatio = std::max(1.0f, sr / effSrHz);
            const float slewC = p.distGermanium ? 0.28f : 0.82f;

            float bL = sigL, bR = sigR;
            if (effRingMix > 0.002f && effRingMode != 4) {
                ringPhase += (2.0f * fb::pi * effRingHz) / sr;
                if (ringPhase >= 2.0f * fb::pi) ringPhase -= 2.0f * fb::pi;
                const float cCos = fb::fastCosRad(ringPhase);
                const float cSin = fb::fastSinRad(ringPhase);
                const float qL = -hilbL + 0.7f * (bL - hilbL); hilbL = bL;
                const float qR = -hilbR + 0.7f * (bR - hilbR); hilbR = bR;
                float rmL = bL * cCos, rmR = bR * cCos;
                if (effRingMode == 1) { rmL = bL * cCos - qL * cSin; rmR = bR * cCos - qR * cSin; }
                else if (effRingMode == 2) { rmL = bL * cCos + qL * cSin; rmR = bR * cCos + qR * cSin; }
                else if (effRingMode == 3) {
                    const float fmIdx = 3.0f + effDistDrv * 7.0f + (bitrmanHold ? 4.5f : 0.0f);
                    const float envG = std::min(1.0f, (std::fabs(bL) + std::fabs(bR)) * 10.0f);
                    rmL = (fb::fastSinRad(ringPhase + bL * fmIdx) - cSin) * 0.42f * envG;
                    rmR = (fb::fastSinRad(ringPhase * 1.005f + bR * fmIdx) - cSin) * 0.42f * envG;
                }
                bL = bL * (1.0f - effRingMix) + rmL * effRingMix;
                bR = bR * (1.0f - effRingMix) + rmR * effRingMix;
            }
            if (effDistMix > 0.002f) {
                const float dL = shapeDistortion(bL, p.distType, effDistDrv);
                const float dR = shapeDistortion(bR, p.distType, effDistDrv);
                slewL += slewC * (dL - slewL);
                slewR += slewC * (dR - slewR);
                bL = bL * (1.0f - effDistMix) + slewL * effDistMix;
                bR = bR * (1.0f - effDistMix) + slewR * effDistMix;
            }
            if (effQuantMix > 0.002f && effQuantInt > 0) {
                const float qL = quantizeBits(bL, p.quantMode, effQuantInt);
                const float qR = quantizeBits(bR, p.quantMode, effQuantInt);
                bL = bL * (1.0f - effQuantMix) + qL * effQuantMix;
                bR = bR * (1.0f - effQuantMix) + qR * effQuantMix;
            }
            if (effSrMix > 0.002f) {
                srCounter += 1.0f;
                if (srCounter >= dsRatio) {
                    srCounter -= dsRatio;
                    srHoldL = bL;
                    srHoldR = bR;
                }
                bL = bL * (1.0f - effSrMix) + srHoldL * effSrMix;
                bR = bR * (1.0f - effSrMix) + srHoldR * effSrMix;
            }
            float busL = bL, busR = bR;
            // Alesis Bitrman Resonant Comb Filter (1x rate: 48 Hz..4000 Hz hollow metallic pipe resonance)
            if (effRingMix > 0.002f && effRingMode == 4) {
                const float dSamp = std::max(12.0f, std::min(1000.0f, sr / std::max(48.0f, effRingHz)));
                const float dSampR = std::min(1010.0f, dSamp * 1.015f);
                auto readComb = [&](const float* buf, float d) {
                    float pos = float(combWrite) - d;
                    while (pos < 0.0f) pos += 1024.0f;
                    int i0 = int(pos) & 1023;
                    int i1 = (i0 + 1) & 1023;
                    float f = pos - float(int(pos));
                    return buf[i0] + (buf[i1] - buf[i0]) * f;
                };
                const float cL = readComb(combBufL, dSamp);
                const float cR = readComb(combBufR, dSampR);
                const float cFb = bitrmanHold ? 0.90f : (0.66f + p.ladderQ * 0.24f);
                combBufL[combWrite] = fb::safe(detail::softClip(busL + cL * cFb));
                combBufR[combWrite] = fb::safe(detail::softClip(busR + cR * cFb));
                combWrite = (combWrite + 1) & 1023;
                busL = busL * (1.0f - effRingMix * 0.5f) + cL * (effRingMix * 0.72f);
                busR = busR * (1.0f - effRingMix * 0.5f) + cR * (effRingMix * 0.72f);
            }
            if (p.destParallel) {
                sigL = (dryBusL * p.destCleanLvl + busL * p.destWetMix) * p.destOutLvl;
                sigR = (dryBusR * p.destCleanLvl + busR * p.destWetMix) * p.destOutLvl;
            } else {
                sigL = (dryBusL * (1.0f - p.destWetMix) + busL * p.destWetMix) * p.destOutLvl;
                sigR = (dryBusR * (1.0f - p.destWetMix) + busR * p.destWetMix) * p.destOutLvl;
            }
        }

        // --- 5. Signal Failure Gate (Dropouts + Bounce + Static/Corrosion) ---
        const bool radioNoiseMuted = ((p.engineMode == MODE_RADIO || p.engineMode == MODE_STORYBOOK) && act.optionToggle);
        const bool radioStorm      = (p.engineMode == MODE_RADIO) && act.optionHold;
        const float effFailDropouts = radioStorm ? 0.92f : p.failDropouts;
        if (effFailDropouts > 0.01f) {
            if (failHoldCnt > 0) {
                --failHoldCnt;
            } else {
                const float r = rng.next();
                const float trig = (p.failSource == 1) ? (0.4f * mainLfoVal + 0.6f * r) : r;
                if (trig < effFailDropouts * (radioStorm ? 0.025f : 0.006f)) {
                    failTarget = 0.0f;
                    failHoldCnt = int(sr * (0.015f + rng.next() * (radioStorm ? 0.090f : 0.145f)));
                } else {
                    failTarget = 1.0f;
                }
            }
            const float bSec = 0.001f + p.failBounce * 0.065f;
            const float bCoeff = fb::fastOnePoleSec(bSec, sr);
            failGate += bCoeff * (failTarget - failGate);

            const float rawN = rng.next() * 2.0f - 1.0f;
            const float statLvl = radioStorm ? 0.36f : p.failStaticLvl * 0.11f;
            const float statN = radioNoiseMuted ? 0.0f : (failBp.process(rawN) * statLvl);
            const float corrL = detail::softClip(sigL * 6.0f) * (radioStorm ? 0.65f : p.failCorrosionLvl * 0.45f);
            const float corrR = detail::softClip(sigR * 6.0f) * (radioStorm ? 0.65f : p.failCorrosionLvl * 0.45f);
            const float inv = 1.0f - failGate;
            sigL = sigL * failGate + (statN + corrL) * inv;
            sigR = sigR * failGate + (statN + corrR) * inv;
        }

        // --- 6. Tremolo / Pladask Falma Async Random AM / Tape T Reverse Tremolo ---
        const float effMainLfoDepth = fb::clamp(p.tremoloDepth + em[ENV_MAIN_LFO_DEPTH] * 0.5f);
        if (p.engineMode == MODE_FALMA && effMainLfoDepth > 0.005f) {
            // Asynchronous stereo random amplitude flutter/chopping (Pladask Elektrisk Falma)
            const float amL = 1.0f - effMainLfoDepth * (1.0f - falmaAmL);
            const float amR = 1.0f - effMainLfoDepth * (1.0f - falmaAmR);
            sigL *= amL;
            sigR *= amR;
        } else if (p.engineMode == MODE_RANDOMATIC && effMainLfoDepth > 0.005f && p.failDropouts > 0.12f) {
            // Ezhi & Aka Tape T "Reverse Tremolo": chaotic gain spikes rather than polite dips!
            const float spike = 0.68f + effMainLfoDepth * (0.15f + 0.95f * mainLfoVal * mainLfoVal);
            sigL = detail::softClip(sigL * spike);
            sigR = detail::softClip(sigR * spike);
        } else if (effMainLfoDepth > 0.005f && p.engineMode != MODE_METEORE) {
            const float trem = 1.0f - effMainLfoDepth * (1.0f - mainLfoVal);
            sigL *= trem;
            sigR *= trem;
        }

        // --- 7. 24dB Moog Ladder Filter (LFO + Self-Mod + Envelope Matrix) + Storybook Pre-Filter Noise ---
        // Meris Ottobit X "NOISE [FILTER]": inject warm dusty film/tape patina & delicate rain-on-window
        // micro-rustles BEFORE the Ladder Filter so Filter shapes guitar + dusty bed as ONE vintage recording!
        if (p.engineMode == MODE_STORYBOOK && act.engaged && !radioNoiseMuted && (p.vinylCrackle > 0.005f || p.noiseLevel > 0.005f)) {
            const float inPk = std::max(std::fabs(inL), std::fabs(inR));
            const float dc = (inPk > noiseDuckEnv) ? (1.0f / (sr * 0.015f)) : (1.0f / (sr * 0.280f));
            noiseDuckEnv += dc * (inPk - noiseDuckEnv);
            const float sbDuck = 1.0f / (1.0f + noiseDuckEnv * 5.0f);
            const float wn = rng.next() * 2.0f - 1.0f;
            // Warm velvety pre-filter film bed (200-800 Hz after Ladder, breathing gently at ~0.35 Hz)
            sbDustLp += (1.0f / (sr * 0.00055f)) * (wn - sbDustLp);
            const float breath = 0.60f + 0.40f * fb::fastSinTurn(sbWowPhase);
            const float bed = sbDustLp * p.noiseLevel * 0.095f * breath * (0.35f + 0.65f * sbDuck);
            // Super delicate sparse "dry leaves / rain on window" filtered micro-rustles (~4-6/sec)
            const float rustleRate = (1.5f + p.vinylCrackle * 10.0f) / sr;
            const float rustL = (rng.next() < rustleRate) ? ((rng.next() * 2.0f - 1.0f) * p.vinylCrackle * 0.16f) : 0.0f;
            const float rustR = (rng.next() < rustleRate) ? ((rng.next() * 2.0f - 1.0f) * p.vinylCrackle * 0.16f) : 0.0f;
            sigL += bed + rustL;
            sigR += bed * 0.94f + rustR;
        }
        const bool ladderDive = (p.engineMode == MODE_LADDER && act.optionHold);
        float targetLadderHz = ladderDive ? 260.0f : p.ladderFreq;
        const float lfoMod = (mainLfoVal - 0.5f) * 2.0f * p.ladderLfoDepth;
        const float envMod = em[ENV_LADDER_FREQ];
        targetLadderHz *= fb::fastPow2(lfoMod * 2.8f + envMod * 4.2f);
        targetLadderHz = std::max(48.0f, std::min(18000.0f, targetLadderHz));
        const float smHz = smLadderHz.process(targetLadderHz);
        const float effLadderQ = ladderDive ? 0.92f : p.ladderQ;
        if (smHz < 17200.0f || effLadderQ > 0.14f || p.ladderSelfMod > 0.02f) {
            sigL = ladderL.process(sigL, smHz, effLadderQ, p.ladderSelfMod, sr);
            sigR = ladderR.process(sigR, smHz, effLadderQ, p.ladderSelfMod, sr);
        }
        // GFI Synesthesia Phono Horn resonant mid peak toggle on Falma Page 1 Right Tap
        if (p.engineMode == MODE_FALMA && act.optionToggle) {
            sigL = phonoNotchL.process(sigL);
            sigR = phonoNotchR.process(sigR);
        }

        // --- 8. Time-Based Engine (12 Topologies incl. Meteore Belton, Bitrman Dual Phaser, Storybook VHS Reverb) ---
        const float timeInL = (p.delayInRouting == 1) ? inL : sigL;
        const float timeInR = (p.delayInRouting == 1) ? inR : sigR;

        // Per-engine Option footswitch momentary/toggle behaviors
        const bool optionChorus = (p.engineMode == MODE_CRUSH && act.optionToggle);
        const bool optionDelay  = (p.engineMode == MODE_LADDER && act.optionToggle);
        const bool uverbCrunch  = (p.engineMode == MODE_UVERB && act.optionToggle);
        const bool tapeOsc      = (p.engineMode == MODE_TAPE && act.optionHold);
        const bool meteoreHavoc = (p.engineMode == MODE_METEORE && act.optionHold);
        const bool storyHold    = (p.engineMode == MODE_STORYBOOK && (act.optionHold || act.page2Freeze));
        const bool uverbFreeze  = (p.engineMode == MODE_UVERB && act.optionHold) || storyHold || act.page2Freeze;
        const bool vinylBrake   = ((p.engineMode == MODE_VINYL || p.engineMode == MODE_RANDOMATIC) && (act.optionHold || act.page2Freeze)) || storyHold;

        // Vinyl needle skip: instant abrupt 68 ms jump + audible stylus thump (not swallowed by smoother!)
        if (act.needleSkip) {
            needleSkipOffset = 68.0f;
            needleThumpEnv = 1.0f;
        }
        needleSkipOffset *= (1.0f - 9.0f / sr);
        needleThumpEnv *= (1.0f - 45.0f / sr);

        // Vinyl / Tape T FSR / Storybook power-down brake: ramps delay readhead backward to wind pitch down!
        const float brakeTarget = vinylBrake ? (storyHold ? 220.0f : 420.0f) : 0.0f;
        vinylBrakeOffset += ((brakeTarget > vinylBrakeOffset) ? (1.6f / sr) : (5.5f / sr)) * (brakeTarget - vinylBrakeOffset);

        int activeTimeType = p.timeType;
        float effTimeMix = fb::clamp(p.timeMix + em[ENV_DELAY_MIX] * 0.5f);
        float effTimeMs  = p.timeMs;
        float effTimeFb  = fb::clamp(p.timeFeedback + em[ENV_DELAY_FEEDBACK] * 0.5f, 0.0f, 0.96f);
        if (optionChorus) { activeTimeType = 2; effTimeMix = std::max(effTimeMix, 0.58f); effTimeMs = 14.0f; }
        if (optionDelay)  { activeTimeType = 0; effTimeMix = std::max(effTimeMix, 0.52f); effTimeMs = 260.0f; effTimeFb = 0.52f; }
        if (tapeOsc)      { effTimeMix = std::max(effTimeMix, 0.72f); effTimeMs = std::max(effTimeMs, 55.0f); }
        if (act.hasTapTempo && (activeTimeType == 0 || activeTimeType == 1 || activeTimeType == 7 || p.engineMode == MODE_TAPE || p.engineMode == MODE_RANDOMATIC)) {
            effTimeMs = std::min(580.0f, tapSec * 1000.0f);
        }
        // Slow Loris envelope-driven pitch droop: fast nimble smoothing when Randomatic has ENV_DELAY_TIME!
        float smMs = 0.0f;
        if (p.engineMode == MODE_RANDOMATIC && std::fabs(p.envDest[ENV_DELAY_TIME]) > 0.05f) {
            const float droopMs = std::max(1.5f, std::min(580.0f, effTimeMs + em[ENV_DELAY_TIME] * 42.0f));
            lorisFastMs += (1.0f / (sr * 0.0055f)) * (droopMs - lorisFastMs);
            smMs = lorisFastMs;
        } else {
            effTimeMs = std::max(0.5f, std::min(580.0f, effTimeMs * (1.0f + em[ENV_DELAY_TIME] * 0.5f)));
            smMs = smTimeMs.process(effTimeMs);
            lorisFastMs = smMs;
        }

        const float effTimeLfoDepth = fb::clamp(p.timeLfoDepth + em[ENV_TIME_LFO_DEPTH] * 0.5f);
        const float effTimeSat = fb::clamp(p.timeSaturation + em[ENV_DELAY_SATURATION] * 0.5f + ((tapeOsc || meteoreHavoc) ? 0.35f : 0.0f));

        // Trails-aware feed: when bypassed, feed silence into delay/reverb so tails ring out naturally!
        const float feedScale = act.engaged ? 1.0f : 0.0f;

        // (A) Special pre-processing feed for Storybook (11) & Caroline Meteore (9) before SRAM uVerb
        float uverbInL = timeInL * feedScale;
        float uverbInR = timeInR * feedScale;

        if (activeTimeType == 11) {
            // MERIS OTTOBIT X PRESET #53 "STORYBOOK" — Soulful ±25-cent tape wow + rare wistful tape slip
            // + intimate, slightly Play-Speed-aged VHS Tape Reverb (articulates every plucked note cleanly!)
            sbWowPhase  += (0.42f * (0.45f + p.timeLfoRate)) / sr;
            sbFlutPhase += (0.17f * (0.45f + p.timeLfoRate)) / sr;
            if (sbWowPhase  >= 1.0f) sbWowPhase  -= 1.0f;
            if (sbFlutPhase >= 1.0f) sbFlutPhase -= 1.0f;
            // Rare wistful tape slip (gentle 100-cent dip every ~4-9 seconds like an aged 16mm reel)
            if (--sbSlipCnt <= 0) {
                sbSlipCnt = int(sr * (3.8f + rng.next() * 5.2f));
                sbSlipEnv = (0.45f + 0.55f * rng.next()) * effTimeLfoDepth;
            }
            sbSlipEnv *= (1.0f - 1.0f / (sr * 0.24f));

            const float sbModL = 0.68f * fb::fastSinTurn(sbWowPhase) + 0.32f * fb::fastSinTurn(sbFlutPhase);
            const float sbModR = 0.68f * fb::fastSinTurn(sbWowPhase + 0.025f) + 0.32f * fb::fastSinTurn(sbFlutPhase + 0.035f);
            const float baseS = (8.5f + sbSlipEnv * 4.5f + vinylBrakeOffset) * 0.001f * sr;
            const float modS  = (2.3f * effTimeLfoDepth) * 0.001f * sr;
            const float dL = std::max(2.0f, std::min(float(kTimeMaxFrames - 8), baseS + sbModL * modS));
            const float dR = std::max(2.0f, std::min(float(kTimeMaxFrames - 8), baseS + sbModR * modS));
            float wL = 0.0f, wR = 0.0f, dummy = 0.0f;
            detail::readLinearStereo(timeBuf, int(kTimeMaxFrames), float(timeWrite) - dL, wL, dummy);
            detail::readLinearStereo(timeBuf, int(kTimeMaxFrames), float(timeWrite) - dR, dummy, wR);
            timeBuf[timeWrite * 2]     = fb::safe(detail::softClip(timeInL * feedScale * (1.0f + effTimeSat * 0.8f)));
            timeBuf[timeWrite * 2 + 1] = fb::safe(detail::softClip(timeInR * feedScale * (1.0f + effTimeSat * 0.8f)));
            if (++timeWrite >= int(kTimeMaxFrames)) timeWrite = 0;
            // Keep articulated warbled note crisp and dry-forward; feed gentle halo into VHS uVerb
            sigL = wL;
            sigR = wR;
            uverbInL = wL;
            uverbInR = wR;
        } else if (activeTimeType == 9) {
            // CAROLINE METEORE: Attack pre-gain overdrive + Belton slapback pre-delay into SRAM tank!
            // Plus user-selectable Rhythmic Pre-Delay Nudge ("Vary Warble": Steady/Env/Euclidean/Random)
            const float nudgeDepth = fb::clamp(p.tremoloDepth + em[ENV_MAIN_LFO_DEPTH] * 0.4f);
            if (nudgeDepth > 0.015f) {
                const int pat = p.mainLfoShape % 11;
                bool trigger = false;
                if (pat == 1) {
                    // Envelope-triggered Vary nudge: fresh chord/pluck nudges pre-delay, then settles steady!
                    if (metEnvCooldown > 0) --metEnvCooldown;
                    const float curE = noiseDuckEnv;
                    if (metEnvCooldown == 0 && curE > 0.055f && (curE - metEnvPrev) > 0.00025f) {
                        trigger = true;
                        metEnvCooldown = int(sr * 0.28f);
                    }
                    metEnvPrev = curE;
                } else if (pat == 9) {
                    // Organic non-consistent random timing (feels like a human hand nudging Vary!)
                    metClkPhase += mainHz / sr;
                    if (metClkPhase >= metRandWait) {
                        metClkPhase = 0.0f;
                        metRandWait = 0.35f + rng.next() * 2.15f;
                        trigger = true;
                    }
                } else {
                    // Rhythmic step clock (Quarter / Dotted 8th / 8th via Clock Subdiv & Tap Tempo!)
                    const float stepMul = (pat == 3 || pat == 4) ? 2.0f : 1.0f; // 16th-note grid for 5/16 & 7/16
                    metClkPhase += (mainHz * stepMul) / sr;
                    if (metClkPhase >= 1.0f) {
                        metClkPhase -= 1.0f;
                        // Bitmasks for Euclidean & syncopated patterns (bit 0 = step 0)
                        static constexpr uint16_t kMasks[11] = {
                            0xFFFFu, // 0: Steady Consistent (1/4, Dotted 8th, or 1/8 via Subdiv!)
                            0x0000u, // 1: Envelope-triggered (handled above)
                            0x00D6u, // 2: Euclidean 5/8  (10110110)
                            0x1249u, // 3: Euclidean 5/16 (1001001001001000)
                            0x55AAu, // 4: Euclidean 7/16 (1010101101010100 -> syncopated 7/16)
                            0x0049u, // 5: Euclidean 3/8  (10010010 — tresillo / dotted feel)
                            0x0029u, // 6: Dotted / Swing (10010100)
                            0x000Fu, // 7: 4-Step Pattern
                            0xFFFFu, // 8: S&H Random Step (~55% fire chance per beat)
                            0x0000u, // 9: Non-consistent Random Timing (handled above)
                            0x00C1u  // 10: Burst & Rest (double nudge then long steady rest)
                        };
                        static constexpr int kLens[11] = {4, 1, 8, 16, 16, 8, 8, 4, 4, 1, 12};
                        const int len = kLens[pat];
                        const int idx = metStepIdx % len;
                        metStepIdx = (metStepIdx + 1) % 48;
                        if (pat == 8) {
                            trigger = (rng.next() < 0.55f);
                        } else {
                            trigger = ((kMasks[pat] >> idx) & 1u) != 0;
                        }
                    }
                }
                if (trigger) {
                    const float spanMs = 2.5f + nudgeDepth * 16.5f; // subtle ±3..19 ms virtual Vary nudge!
                    if (pat == 7) {
                        static constexpr float k4[4] = {-0.85f, 0.55f, -0.35f, 0.95f};
                        metNudgeTgtMs = k4[metStepIdx & 3] * spanMs;
                    } else {
                        // Guarantee an audible nudge away from current target so every pulse breathes cleanly
                        float nextOff = (rng.next() * 2.0f - 1.0f) * spanMs;
                        if (std::fabs(nextOff - metNudgeTgtMs) < spanMs * 0.45f) {
                            nextOff = (metNudgeTgtMs >= 0.0f) ? (-spanMs * (0.45f + 0.50f * rng.next()))
                                                              : ( spanMs * (0.45f + 0.50f * rng.next()));
                        }
                        metNudgeTgtMs = nextOff;
                    }
                }
                // Smooth human-hand knob-turn glide (~48 ms) -> momentary analog warble, then settles steady!
                metNudgeMs += (1.0f / (sr * 0.048f)) * (metNudgeTgtMs - metNudgeMs);
            } else {
                metNudgeMs += (1.0f / (sr * 0.048f)) * (0.0f - metNudgeMs);
                metNudgeTgtMs = 0.0f;
            }

            const float mDrv = 1.0f + p.distDrive * 10.5f + (meteoreHavoc ? 6.0f : 0.0f);
            const float mNorm = 1.0f / (1.0f + 0.24260f * fb::fastLog2(mDrv));
            const float drvL = detail::softClip(timeInL * feedScale * mDrv) * mNorm;
            const float drvR = detail::softClip(timeInR * feedScale * mDrv) * mNorm;
            const float preMs = std::max(14.0f, std::min(560.0f, smMs + metNudgeMs));
            const float preS = std::max(8.0f, std::min(float(kTimeMaxFrames - 8), preMs * 0.001f * sr));
            float pL = 0.0f, pR = 0.0f;
            detail::readLinearStereo(timeBuf, int(kTimeMaxFrames), float(timeWrite) - preS, pL, pR);
            timeBuf[timeWrite * 2]     = fb::safe(drvL);
            timeBuf[timeWrite * 2 + 1] = fb::safe(drvR);
            if (++timeWrite >= int(kTimeMaxFrames)) timeWrite = 0;
            uverbInL = pL;
            uverbInR = pR;
        }

        // Keep compact SRAM uVerb silently pre-fed on non-uVerb engines so Page 2 Freeze works instantly on EVERY preset!
        // When only pre-feeding in the background, run at half-rate (24 kHz) to save ~50% uVerb CPU.
        float uverbOutL = 0.0f, uverbOutR = 0.0f;
        const bool activeUverb = (activeTimeType == 6 || activeTimeType == 9 || activeTimeType == 11 || act.page2Freeze || freezeBlend > 0.002f);
        if (activeUverb || ((++uverbSub & 1u) == 0u)) {
            const float srrStep = (p.engineMode == MODE_UVERB)
                ? (uverbCrunch ? 7.5f : (act.bandwidth == 0 ? 5.0f : (act.bandwidth == 1 ? 2.5f : 1.0f)))
                : (activeTimeType == 9 ? 1.8f : (activeTimeType == 11 ? 2.4f : (act.page2Freeze ? 2.0f : 1.0f)));
            const float uDecay = meteoreHavoc ? 0.996f : ((activeTimeType == 6 || activeTimeType == 9 || activeTimeType == 11) ? effTimeFb : 0.72f);
            const float uDiff  = (activeTimeType == 6 || activeTimeType == 9 || activeTimeType == 11) ? p.timeDiffusion : 0.85f;
            // On Meteore HAVOC, keep feeding live driven signal so oscillation swells & builds!
            const bool uFreezeNow = meteoreHavoc ? false : uverbFreeze;
            // Keep Storybook VHS reverb gentle/subtle in internal pitch mod so tank stays intimate, never seasick!
            const float uModD = (activeTimeType == 11) ? (effTimeLfoDepth * 0.22f) : effTimeLfoDepth;
            uverb.process(uverbInL, uverbInR, uDecay, uDiff,
                          effTimeSat, tLfoL, tLfoR, uModD, srrStep, uFreezeNow, uverbOutL, uverbOutR);
        }

        if (activeTimeType == 6) {
            if (effTimeMix > 0.002f || !act.engaged) {
                if (act.engaged) {
                    sigL = sigL * (1.0f - effTimeMix * 0.40f) + uverbOutL * (effTimeMix * 1.45f);
                    sigR = sigR * (1.0f - effTimeMix * 0.40f) + uverbOutR * (effTimeMix * 1.45f);
                } else {
                    sigL = uverbOutL * effTimeMix;
                    sigR = uverbOutR * effTimeMix;
                }
            }
        } else if (activeTimeType == 9) {
            // Caroline Meteore Dark / Balanced / Bright voicing on Belton tank output (clean dry preserved!)
            const int brightSel = act.optionToggle ? 2 : act.bandwidth;
            if (brightSel != lastMetBright) {
                lastMetBright = brightSel;
                const float hz = (brightSel == 0) ? 2100.0f : ((brightSel == 1) ? 4200.0f : 7800.0f);
                metToneL.setLowPass(sr, hz, 0.80f);
                metToneR.setLowPass(sr, hz, 0.80f);
            }
            const float tankL = metToneL.process(uverbOutL);
            const float tankR = metToneR.process(uverbOutR);
            if (act.engaged) {
                sigL = inL * (1.0f - effTimeMix * 0.30f) + tankL * (effTimeMix * 1.55f);
                sigR = inR * (1.0f - effTimeMix * 0.30f) + tankR * (effTimeMix * 1.55f);
            } else {
                sigL = tankL * effTimeMix;
                sigR = tankR * effTimeMix;
            }
        } else if (activeTimeType == 11) {
            // Ottobit X Storybook VHS Reverb: crisp, intimate warbled notes 82% forward + close, warm dusty VHS halo!
            // On Hold (storyHold), swell the frozen fairytale cloud smoothly into the foreground.
            const float haloGain = storyHold ? 1.35f : (effTimeMix * 0.82f);
            const float haloL = sbDarkLpL.process(uverbOutL) * haloGain;
            const float haloR = sbDarkLpR.process(uverbOutR) * haloGain;
            if (act.engaged) {
                sigL = sigL * 0.86f + haloL;
                sigR = sigR * 0.86f + haloR;
            } else {
                sigL = haloL;
                sigR = haloR;
            }
        } else if (activeTimeType == 10) {
            // ALESIS BITRMAN DUAL 4-STAGE STEREO ALL-PASS PHASER
            const float lfoL = 0.5f + 0.5f * tLfoL;
            const float lfoR = 0.5f + 0.5f * tLfoR;
            const float fL = 220.0f * fb::fastPow2(lfoL * effTimeLfoDepth * 3.807355f);
            const float fR = 220.0f * fb::fastPow2(lfoR * effTimeLfoDepth * 3.807355f);
            const float tL = fb::fastTanPi(std::min(fL, sr * 0.4f) / sr);
            const float tR = fb::fastTanPi(std::min(fR, sr * 0.4f) / sr);
            const float aL = (1.0f - tL) / (1.0f + tL);
            const float aR = (1.0f - tR) / (1.0f + tR);
            const float pFb = bitrmanHold ? 0.84f : (0.35f + effTimeFb * 0.50f);
            float xL = detail::softClip(sigL + phFbL * pFb);
            float xR = detail::softClip(sigR + phFbR * pFb);
            for (int st = 0; st < 4; ++st) {
                const float yL = -aL * xL + phApL[st];
                phApL[st] = xL + aL * yL;
                xL = yL;
                const float yR = -aR * xR + phApR[st];
                phApR[st] = xR + aR * yR;
                xR = yR;
            }
            phFbL = fb::safe(xL);
            phFbR = fb::safe(xR);
            if (act.engaged) {
                sigL = sigL * (1.0f - effTimeMix * 0.45f) + xL * (effTimeMix * 0.65f);
                sigR = sigR * (1.0f - effTimeMix * 0.45f) + xR * (effTimeMix * 0.65f);
            }
        } else if (effTimeMix > 0.002f || !act.engaged || needleSkipOffset > 0.5f || vinylBrakeOffset > 0.5f) {
            // Delay / Tape / Chorus / Flanger / VinylWarp / Slapback / Thru-Zero in SDRAM
            float modRangeMs = 3.2f;
            if (activeTimeType == 2 || activeTimeType == 5) modRangeMs = 4.5f;
            else if (activeTimeType == 3 || activeTimeType == 8) modRangeMs = 2.8f;
            else if (activeTimeType == 4) modRangeMs = (p.engineMode == MODE_RANDOMATIC) ? 14.0f : (p.engineMode == MODE_FALMA ? 9.5f : 6.5f);

            const float liveMs = std::min(920.0f, smMs + needleSkipOffset + vinylBrakeOffset);
            const float baseSamp = liveMs * 0.001f * sr;
            const float modSamp  = modRangeMs * 0.001f * sr * effTimeLfoDepth;
            const float dL = std::max(2.0f, std::min(float(kTimeMaxFrames - 8), baseSamp + tLfoL * modSamp));
            const float dR = std::max(2.0f, std::min(float(kTimeMaxFrames - 8), baseSamp * (activeTimeType == 5 ? 1.18f : 1.02f) + tLfoR * modSamp));

            float wL = 0.0f, wR = 0.0f, dummy = 0.0f;
            detail::readLinearStereo(timeBuf, int(kTimeMaxFrames), float(timeWrite) - dL, wL, dummy);
            detail::readLinearStereo(timeBuf, int(kTimeMaxFrames), float(timeWrite) - dR, dummy, wR);

            // Audible stylus bump/scratch when Vinyl Needle Skip is tapped
            if (needleThumpEnv > 0.01f) {
                const float scratch = (rng.next() * 2.0f - 1.0f) * needleThumpEnv * 0.32f;
                wL += scratch;
                wR += scratch * 0.85f;
            }

            // Tape crinkle dropouts
            if (p.timeCrinkle > 0.01f) {
                const float tgt = (rng.next() < p.timeCrinkle * 0.0035f) ? 0.35f : 1.0f;
                crinkleEnv += 0.012f * (tgt - crinkleEnv);
                wL *= crinkleEnv;
                wR *= crinkleEnv;
            }

            // Tape saturation + feedback tone shaping
            const float tDrv = 1.0f + effTimeSat * 3.5f;
            wL = detail::softClip(wL * tDrv) / detail::softClip(tDrv);
            wR = detail::softClip(wR * tDrv) / detail::softClip(tDrv);
            wL = timeLpL.process(timeHpL.process(wL));
            wR = timeLpR.process(timeHpR.process(wR));

            const float fbUse = tapeOsc ? 0.985f : ((activeTimeType == 4 || activeTimeType == 2) ? (effTimeFb * 0.25f) : effTimeFb);
            if (activeTimeType == 0) {
                timeBuf[timeWrite * 2]     = fb::safe(detail::softClip(timeInL * feedScale + wR * fbUse));
                timeBuf[timeWrite * 2 + 1] = fb::safe(detail::softClip(timeInR * feedScale + wL * fbUse));
            } else {
                timeBuf[timeWrite * 2]     = fb::safe(detail::softClip(timeInL * feedScale + wL * fbUse));
                timeBuf[timeWrite * 2 + 1] = fb::safe(detail::softClip(timeInR * feedScale + wR * fbUse));
            }
            if (++timeWrite >= int(kTimeMaxFrames)) timeWrite = 0;

            if (act.engaged) {
                if (activeTimeType == 8) {
                    sigL = sigL * (1.0f - effTimeMix) - wL * effTimeMix;
                    sigR = sigR * (1.0f - effTimeMix) - wR * effTimeMix;
                } else if (activeTimeType == 4) {
                    sigL = sigL * (1.0f - effTimeMix) + wL * effTimeMix;
                    sigR = sigR * (1.0f - effTimeMix) + wR * effTimeMix;
                } else {
                    sigL = sigL * (1.0f - effTimeMix * 0.45f) + wL * effTimeMix;
                    sigR = sigR * (1.0f - effTimeMix * 0.45f) + wR * effTimeMix;
                }
            } else {
                sigL = wL * effTimeMix;
                sigR = wR * effTimeMix;
            }
        }

        // Page 2 universal Freeze blend on non-uVerb engines!
        const float fzTarget = (act.engaged && act.page2Freeze && activeTimeType != 6 && activeTimeType != 9 && activeTimeType != 11) ? 0.72f : 0.0f;
        freezeBlend += (fzTarget - freezeBlend) * (fzTarget > freezeBlend ? (1.0f / (sr * 0.025f)) : (1.0f / (sr * 0.35f)));
        if (freezeBlend > 0.002f) {
            sigL = sigL * (1.0f - freezeBlend * 0.45f) + uverbOutL * (freezeBlend * 1.45f);
            sigR = sigR * (1.0f - freezeBlend * 0.45f) + uverbOutR * (freezeBlend * 1.45f);
        }

        // --- 9. Physical Spinning Vinyl & Dynamic Per-Engine Noise Generator (only while engaged!) ---
        {
            // Always track smooth input envelope so ducking / reactive texture is instant & click-free
            const float inPeak = std::max(std::fabs(inL), std::fabs(inR));
            const float duckCoeff = (inPeak > noiseDuckEnv) ? (1.0f / (sr * 0.012f)) : (1.0f / (sr * 0.260f));
            noiseDuckEnv += duckCoeff * (inPeak - noiseDuckEnv);
        }
        // Storybook already injects its Ottobit X pre-filter NOISE [FILTER] cleanly before the Ladder Filter!
        if (act.engaged && !radioNoiseMuted && p.engineMode != MODE_STORYBOOK) {
            const float effNoise = fb::clamp(p.noiseLevel + em[ENV_NOISE_LVL] * 0.35f);
            if (p.vinylCrackle > 0.005f || p.vinylRumble > 0.005f || effNoise > 0.005f) {
                static constexpr float kRpmHz[4] = {16.67f / 60.0f, 33.33f / 60.0f, 45.0f / 60.0f, 78.0f / 60.0f};
                prevPlatterPhase = platterPhase;
                platterPhase += kRpmHz[p.vinylRpm & 3] / sr;
                if (platterPhase >= 1.0f) platterPhase -= 1.0f;

                // Eccentric platter groove swish (once per RPM revolution: gentle organic "shhh-whhh")
                const float swish = 0.32f + 0.68f * (0.5f + 0.5f * fb::fastSinTurn(platterPhase));
                // Envelope ducking (blooms naturally in spaces between notes) & play-reactive gate
                const float duckFactor = 1.0f / (1.0f + noiseDuckEnv * 8.0f);
                const float playGate   = std::min(1.0f, noiseDuckEnv * 9.5f);

                // Slow random burst cluster for organic dust patches (never flat uniform static!)
                if (--vinylDustHold <= 0) {
                    vinylDustHold = int(sr * (0.045f + rng.next() * 0.220f));
                    vinylDustTarget = (rng.next() < 0.34f) ? (0.75f + 0.55f * rng.next()) : (0.12f + 0.25f * rng.next());
                }
                vinylDustBurst += (1.0f / (sr * 0.028f)) * (vinylDustTarget - vinylDustBurst);

                // Slow ionosphere / tape wander & choppy stutter gate for Radio / Crush / Glitch
                if (--noiseDriftHold <= 0) {
                    noiseDriftHold = int(sr * (0.14f + rng.next() * 0.55f));
                    noiseDriftTarget = 0.18f + 0.95f * rng.next();
                }
                noiseDrift += (1.0f / (sr * 0.11f)) * (noiseDriftTarget - noiseDrift);

                if (--noiseStutterCnt <= 0) {
                    const bool choppy = (p.engineMode == MODE_GLITCH || p.engineMode == MODE_CRUSH);
                    noiseStutterCnt = int(sr * (choppy ? (0.018f + rng.next() * 0.085f) : (0.035f + rng.next() * 0.160f)));
                    noiseStutterTarget = (rng.next() < (choppy ? 0.42f : 0.62f)) ? (0.75f + 0.35f * rng.next()) : 0.04f;
                }
                noiseStutterGate += (1.0f / (sr * 0.006f)) * (noiseStutterTarget - noiseStutterGate);

                float addL = 0.0f, addR = 0.0f;
                const float wNoise = rng.next() * 2.0f - 1.0f;

                // Degraded warm analog texture (lo-fi ~3.8 kHz oxide grain -> soft tape saturation -> dark 760 Hz LP + 340 Hz body)
                // Completely eliminates harsh papery 2-12 kHz hiss while keeping rich, dusty, degraded warmth!
                const float degRate = (2800.0f + 1600.0f * noiseDrift) / sr;
                degPhase += degRate;
                if (degPhase >= 1.0f) {
                    degPhase -= 1.0f;
                    // Quantized/warm-gritty oxide step with subtle micro-flutter
                    degHold = detail::softClip(wNoise * 1.45f);
                }
                const float warmDark = warmLp.process(degHold);
                const float warmBody = warmBodyBp.process(degHold);
                // Cascade 1-pole dark silk filter so top-end fizz is completely tamed
                degLpState += (1.0f / (sr * 0.00042f)) * ((warmDark * 0.72f + warmBody * 0.45f) - degLpState);
                const float warmBed = detail::softClip(degLpState * 1.35f);

                if (p.vinylCrackle > 0.005f) {
                    const float c = p.vinylCrackle;

                    // (A) Rhythmic once-per-revolution groove scratch (primary at 0.22, softer dust spot at 0.68)
                    const bool hitPrimary = (prevPlatterPhase < 0.22f && platterPhase >= 0.22f);
                    const bool hitSecond  = (prevPlatterPhase < 0.68f && platterPhase >= 0.68f);
                    if (hitPrimary && rng.next() < (0.35f + c * 0.62f)) {
                        scratchEnv = (0.65f + 0.50f * rng.next()) * c;
                    } else if (hitSecond && rng.next() < (0.20f + c * 0.45f)) {
                        scratchEnv = std::max(scratchEnv, (0.30f + 0.30f * rng.next()) * c);
                    }
                    if (scratchEnv > 0.0005f) {
                        const float snap = scratchEnv * (0.45f + 0.55f * wNoise);
                        scratchTone += (1.0f / (sr * 0.0018f)) * (snap - scratchTone);
                        // Crisp stylus click + woody cartridge body thump (slightly offset L/R for realism)
                        const float scrSig = (snap - scratchTone) * 0.55f + scratchTone * 0.85f;
                        addL += scrSig * 0.32f;
                        addR += scrSig * 0.26f;
                        scratchEnv *= (1.0f - 1.0f / (sr * 0.0042f));
                    }

                    // (B) Sparse clustered stylus micro-ticks (crisp dust clicks in waves, NOT steady snow)
                    const float tickRate = (2.2f + c * 22.0f) * vinylDustBurst / sr;
                    const float rawTickL = (rng.next() < tickRate) ? ((rng.next() * 2.0f - 1.0f) * (0.4f + 0.6f * rng.next())) : 0.0f;
                    const float rawTickR = (rng.next() < tickRate * 0.94f) ? ((rng.next() * 2.0f - 1.0f) * (0.4f + 0.6f * rng.next())) : 0.0f;
                    addL += tickHpL.process(rawTickL) * c * 0.42f;
                    addR += tickHpR.process(rawTickR) * c * 0.42f;

                    // (C) Distinct stereo resonant vinyl POPS (woody 3.5 ms transient body!)
                    const float popRate = (0.35f + c * 3.8f) * (0.35f + 0.65f * vinylDustBurst) / sr;
                    if (rng.next() < popRate) {
                        popEnvL = (0.55f + 0.45f * rng.next()) * c;
                        popPolL = (rng.next() < 0.5f) ? 1.0f : -1.0f;
                    }
                    if (rng.next() < popRate * 0.92f) {
                        popEnvR = (0.55f + 0.45f * rng.next()) * c;
                        popPolR = (rng.next() < 0.5f) ? 1.0f : -1.0f;
                    }
                    float pInL = 0.0f, pInR = 0.0f;
                    if (popEnvL > 0.0005f) {
                        pInL = popEnvL * popPolL * (0.65f + 0.35f * wNoise);
                        popEnvL *= (1.0f - 1.0f / (sr * 0.0028f));
                    }
                    if (popEnvR > 0.0005f) {
                        pInR = popEnvR * popPolR * (0.65f + 0.35f * wNoise);
                        popEnvR *= (1.0f - 1.0f / (sr * 0.0028f));
                    }
                    addL += popBpL.process(pInL) * 0.72f + pInL * 0.14f;
                    addR += popBpR.process(pInR) * 0.72f + pInR * 0.14f;

                    // (D) Warm, degraded platter-swished wax groove floor (velvety low-mid warmth, zero bright hiss)
                    const float grooveBed = warmBed * c * 0.030f * swish * (0.20f + 0.80f * duckFactor);
                    addL += grooveBed;
                    addR += grooveBed * 0.92f;
                }

                if (p.vinylRumble > 0.005f) {
                    // Bearing rumble synced to spinning platter eccentricity + warm dark wax body
                    const float rumb = rumbleLp.process(wNoise) * p.vinylRumble * 0.17f * (0.55f + 0.45f * swish);
                    const float waxBody = warmBed * p.vinylRumble * 0.024f * swish * (0.22f + 0.78f * duckFactor);
                    addL += rumb + waxBody;
                    addR += rumb + waxBody;
                }

                if (effNoise > 0.005f) {
                    float nSig = 0.0f;
                    if (p.noiseType == 0 || p.noiseType == 1) {
                        const float humHz = (p.noiseType == 0) ? 60.0f : 50.0f;
                        humPhase += (2.0f * fb::pi * humHz) / sr;
                        if (humPhase >= 2.0f * fb::pi) humPhase -= 2.0f * fb::pi;
                        nSig = detail::softClip((fb::fastSinRad(humPhase) * 0.65f + fb::fastSinRad(humPhase * 2.0f) * 0.22f + fb::fastSinRad(humPhase * 3.0f) * 0.25f) * 1.3f) * 0.11f;
                    } else if (p.noiseType == 2) {
                        // Degraded amber oxide warmth (gritty lo-fi patina, zero shrill hiss)
                        nSig = (warmBed * 0.80f + warmDark * 0.30f) * 0.085f;
                    } else if (p.noiseType == 3) {
                        // Warm dusty wool & worn tape patina (dark pink + degraded oxide body, zero raw white leak)
                        pinkB0 = 0.997f * pinkB0 + degHold * 0.026f;
                        pinkB1 = 0.985f * pinkB1 + degHold * 0.028f;
                        pinkB2 = 0.955f * pinkB2 + warmDark * 0.042f;
                        nSig = ((pinkB0 + pinkB1 + pinkB2) * 0.55f + warmBed * 0.55f) * 0.095f;
                    } else {
                        // Deep subterranean warm brown/red analog rumble
                        redState = 0.993f * redState + warmDark * 0.055f;
                        nSig = detail::softClip(redState * 1.4f) * 0.16f;
                    }

                    // Engine-specific dynamic modulation so noise ALWAYS breathes, ducks, sweeps, or stutters!
                    float dynL = 1.0f, dynR = 1.0f;
                    const float tLfoNormL = 0.5f + 0.5f * tLfoL;
                    const float tLfoNormR = 0.5f + 0.5f * tLfoR;
                    switch (p.engineMode) {
                        case MODE_RADIO: // AM ionosphere wander + stutter bursts + ducking
                            dynL = noiseDrift * (0.35f + 0.65f * noiseStutterGate) * (0.28f + 0.72f * duckFactor);
                            dynR = dynL * (0.85f + 0.30f * tLfoNormR);
                            break;
                        case MODE_TAPE: // Cassette compander breath (ducks under strums) + Wow & Flutter swell
                            dynL = (0.22f + 0.78f * duckFactor) * (0.50f + 0.50f * tLfoNormL);
                            dynR = (0.22f + 0.78f * duckFactor) * (0.50f + 0.50f * tLfoNormR);
                            break;
                        case MODE_UVERB: // Slow LFO-breathing stereo halo that ducks beneath notes
                            dynL = (0.25f + 0.75f * duckFactor) * (0.35f + 0.65f * tLfoNormL);
                            dynR = (0.25f + 0.75f * duckFactor) * (0.35f + 0.65f * tLfoNormR);
                            break;
                        case MODE_CRUSH: // Input-reactive digital clock chatter & stutter (silent when not playing!)
                            dynL = (0.05f + 0.95f * playGate) * noiseStutterGate;
                            dynR = dynL * (0.65f + 0.35f * mainLfoVal);
                            break;
                        case MODE_LADDER: // Sweeps rhythmically with the Main LFO + envelope ducking
                            dynL = (0.12f + 0.88f * mainLfoVal) * (0.32f + 0.68f * duckFactor);
                            dynR = (0.12f + 0.88f * (1.0f - mainLfoVal * 0.7f)) * (0.32f + 0.68f * duckFactor);
                            break;
                        case MODE_VINYL: // Platter-locked eccentric swish + ducking (subtle wax floor under pops/ticks)
                            dynL = swish * (0.18f + 0.82f * duckFactor) * 0.58f;
                            dynR = swish * (0.18f + 0.82f * duckFactor) * 0.52f;
                            break;
                        case MODE_STORYBOOK: // Ottobit X nostalgic VHS hush: slow dreamy breath + ducking
                            dynL = (0.20f + 0.80f * duckFactor) * (0.45f + 0.55f * (0.5f + 0.5f * fb::fastSinTurn(sbWowPhase)));
                            dynR = (0.20f + 0.80f * duckFactor) * (0.45f + 0.55f * (0.5f + 0.5f * fb::fastSinTurn(sbWowPhase + 0.25f)));
                            break;
                        case MODE_METEORE: // Subtle warm Belton spring floor that ducks under guitar
                            dynL = (0.18f + 0.82f * duckFactor) * (0.55f + 0.45f * tLfoNormL);
                            dynR = (0.18f + 0.82f * duckFactor) * (0.55f + 0.45f * tLfoNormR);
                            break;
                        case MODE_RANDOMATIC: // Slow Loris / Tape T play-reactive warm clock sputter
                            dynL = (0.12f + 0.88f * playGate) * (0.35f + 0.65f * noiseStutterGate);
                            dynR = (0.12f + 0.88f * playGate) * (0.35f + 0.65f * noiseDrift);
                            break;
                        case MODE_FALMA: // Pladask Falma asynchronous L/R random-AM fluttered warm patina
                            dynL = (0.22f + 0.78f * falmaAmL) * (0.28f + 0.72f * duckFactor);
                            dynR = (0.22f + 0.78f * falmaAmR) * (0.28f + 0.72f * duckFactor);
                            break;
                        case MODE_BITRMAN: // Play-reactive ModFX metallic clock hash
                            dynL = (0.06f + 0.94f * playGate) * noiseStutterGate;
                            dynR = (0.06f + 0.94f * playGate) * (0.40f + 0.60f * tLfoNormR);
                            break;
                        case MODE_GLITCH: // Rhythmic choppy stutter slices tied to playing + Main LFO
                        default:
                            dynL = (0.08f + 0.92f * playGate) * noiseStutterGate * (0.35f + 0.65f * mainLfoVal);
                            dynR = (0.08f + 0.92f * playGate) * noiseStutterGate * (0.35f + 0.65f * (1.0f - mainLfoVal * 0.6f));
                            break;
                    }
                    addL += nSig * effNoise * dynL;
                    addR += nSig * effNoise * dynR;
                }
                sigL += addL;
                sigR += addR;
            }
        }

        // --- 10. Post-Compressor (when compLocation == 1) ---
        if (act.engaged && p.compLocation == 1) processCompressor(sigL, sigR, p);

        // --- 11. Master 3-Band Output EQ + Wet/Dry Mix + Master Level ---
        if (act.engaged && eqActive) {
            sigL = eqTreb[0].process(eqMid[0].process(eqBass[0].process(sigL)));
            sigR = eqTreb[1].process(eqMid[1].process(eqBass[1].process(sigR)));
        }

        const float mixTarget = fb::clamp(p.masterMix);
        float m = smMix.process(mixTarget);
        if (std::fabs(mixTarget - m) < 0.0002f) m = mixTarget;

        const float lvlTarget = 0.45f + fb::clamp(act.outputLevel) * 2.10f; // 0.55 -> ~1.6x (+4 dB guitar makeup)
        const float lvl = smLevel.process(lvlTarget);

        if (!act.engaged) {
            // Trails-enabled bypass for Tape / uVerb / Delay / Storybook / Meteore
            const bool trails = (p.engineMode == MODE_TAPE || p.engineMode == MODE_UVERB || p.engineMode == MODE_STORYBOOK || p.engineMode == MODE_METEORE || p.timeType == 0 || p.timeType == 1 || p.timeType == 6 || p.timeType == 9 || p.timeType == 11);
            outL = fb::safe(inL + (trails ? sigL * 0.75f : 0.0f));
            outR = fb::safe(inR + (trails ? sigR * 0.75f : 0.0f));
        } else {
            const float dryG = (m >= 0.999f) ? 0.0f : (1.0f - m);
            const float wetG = (m <= 0.001f) ? 0.0f : m;
            outL = fb::safe(detail::softClip((inL * dryG + sigL * wetG) * lvl * 0.96f));
            outR = fb::safe(detail::softClip((inR * dryG + sigR * wetG) * lvl * 0.96f));
        }
    }
};

} // namespace hhsignalwreck
