#pragma once
// HothouseBitFallout — Authentic 3-page WMD Geiger Counter / Pro inspired
// wavetable waveshaper, sample-rate reducer, bit-depth/mask crusher & CV engine.
//
// All 252 mathematical waveshaping lookup tables (252 x 256 = 64,512 floats,
// ~258 KB) are generated deterministically into SDRAM during init() so fast
// internal SRAM stays lean and Flash stays tiny.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "../shared/dsp.h"

namespace hhbitfallout {

static constexpr int   kTableCount   = 252;
static constexpr int   kTableSize    = 256;
static constexpr size_t kTotalFloats = size_t(kTableCount) * size_t(kTableSize); // 64,512 floats (~258 KB SDRAM)
static constexpr float kPi           = 3.14159265358979323846f;
static constexpr float kTwoPi        = 6.28318530717958647692f;

struct Params {
    // Page 0 (Up · Main): Standardized 6-knob layout
    float sampleRate = 0.85f; // Knob 1 (Top-Left): ~280 Hz -> 48 kHz
    float bitDepth   = 0.85f; // Knob 2 (Top-Mid):  1-bit..12-bit or 8-bit Mask
    float mix        = 0.85f; // Knob 3 (Top-Right): Wet / Dry (or Preamp) balance
    float waveTable  = 0.12f; // Knob 4 (Bot-Left):  0..251 (hex 00..FB)
    float gain       = 0.45f; // Knob 5 (Bot-Mid):   Analog preamp gain
    float level      = 0.65f; // Knob 6 (Bot-Right): Master output level

    // Page 1 (Center · Shape)
    float tone       = 0.50f; // Preamp tone stack (CCW dark -> CW bright)
    float filterCut  = 0.90f; // Post-shaper resonant low-pass (180 Hz -> 18 kHz)
    float filterRes  = 0.15f; // Post-filter resonance
    float morph      = 0.00f; // Wavetable morph (0 = stepped, 1 = blend to N+1)
    float gate       = 0.05f; // Input noise gate / Velcro threshold
    float spread     = 0.15f; // Stereo clock/table offset (0 = authentic mono)

    // Page 2 (Down · Mod & Presets)
    float modRate    = 0.30f; // LFO / S&H / Geiger rate (0.08 Hz -> 18 Hz)
    float modToRate  = 0.50f; // Bipolar CV -> Sample Rate (0.5 = off)
    float modToTable = 0.50f; // Bipolar CV -> Wave Table (0.5 = off)
    float modToBits  = 0.50f; // Bipolar CV -> Bit Depth / Mask (0.5 = off)
    float modToFilt  = 0.50f; // Bipolar CV -> Post Filter (0.5 = off)
    float envDepth   = 0.50f; // Bipolar Input Env Follower (0.5 = off)

    // 6 independent per-page toggles (0 = Up, 1 = Center, 2 = Down)
    int bitMode      = 0;     // P0 Mid:   0=Bit Depth, 1=Bit Mask (AND), 2=XOR/Fold
    int bitOrder     = 0;     // P0 Right: 0=Post-Table, 1=Pre-Table, 2=Pre+Post
    int toneMode     = 0;     // P1 Mid:   0=Tone On, 1=Tone Defeat, 2=Bass Boost
    int mixSource    = 0;     // P1 Right: 0=Dry Mix, 1=Preamp Mix, 2=Clean Sub
    int modShape     = 0;     // P2 Mid:   0=Triangle, 1=Stepped S&H, 2=Geiger Random
    int chaosTarget  = 0;     // P2 Right: 0=Table Jump, 1=1-Bit Crush, 2=Geiger Meltdown

    // Live performance flags
    bool engaged     = true;
    bool chaosActive = false; // Momentary or latched right-footswitch chaos
    int  tableOffset = 0;     // Stepped table offset from Page 1 right footswitch
};

// Fast branchless rational tanh approximation for per-sample saturation
inline float fastTanh(float x) {
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Fast triangle fold into [-1, 1]
inline float triangleFold(float x) {
    // Wrap to [-2, 2]
    float t = x + 1.0f;
    t = t - 4.0f * std::floor(t * 0.25f);
    if (t > 2.0f) t = 4.0f - t;
    return t - 1.0f;
}

// Bit-reversal of 8-bit integer
inline uint8_t reverseBits8(uint8_t b) {
    b = uint8_t(((b & 0xF0u) >> 4) | ((b & 0x0Fu) << 4));
    b = uint8_t(((b & 0xCCu) >> 2) | ((b & 0x33u) << 2));
    b = uint8_t(((b & 0xAAu) >> 1) | ((b & 0x55u) << 1));
    return b;
}

// Deterministic xorshift32 PRNG (bounded state, never zero)
struct FastRng {
    uint32_t state = 0x13579BDFu;
    inline uint32_t nextU32() {
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x ? x : 0x2468ACE1u;
        return state;
    }
    inline float nextBipolar() {
        return float(int32_t(nextU32() >> 8)) * (1.0f / 8388608.0f) - 1.0f;
    }
    inline float nextUnipolar() {
        return float(nextU32() >> 8) * (1.0f / 16777216.0f);
    }
};

// Simple 2-pole Cytomic/Chamberlin SVF low-pass for post-shaper anti-aliasing
struct SvFilter {
    float ic1 = 0.0f;
    float ic2 = 0.0f;

    void reset() { ic1 = ic2 = 0.0f; }

    inline float processLP(float v0, float g, float k) {
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float a3 = g * a2;
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = fb::safe(2.0f * v1 - ic1);
        ic2 = fb::safe(2.0f * v2 - ic2);
        return v2;
    }
};

struct DcBlocker {
    float x1 = 0.0f;
    float y1 = 0.0f;
    void reset() { x1 = y1 = 0.0f; }
    inline float process(float x) {
        const float y = x - x1 + 0.9975f * y1;
        x1 = x;
        y1 = fb::safe(y);
        return y1;
    }
};

struct OnePole {
    float z = 0.0f;
    void reset() { z = 0.0f; }
    inline float process(float x, float a) {
        z += a * (x - z);
        return z;
    }
};

struct Engine {
    float* tables = nullptr; // Points to kTotalFloats in SDRAM
    float sr = 48000.0f;
    float invSr = 1.0f / 48000.0f;

    // Reported telemetry for browser status bar / diagnostics
    int   activeTableIndex = 0;
    float reportedRateHz   = 48000.0f;
    float reportedBits     = 8.0f;
    uint8_t reportedMask   = 0xFFu;
    float currentMod       = 0.0f;

    // Smoothed controls
    float sRate   = 0.85f;
    float sBits   = 0.85f;
    float sMix    = 0.85f;
    float sTable  = 0.12f;
    float sGain   = 0.45f;
    float sLevel  = 0.65f;
    float sTone   = 0.50f;
    float sFilt   = 0.90f;
    float sRes    = 0.15f;
    float sMorph  = 0.00f;
    float sGate   = 0.05f;
    float sSpread = 0.15f;
    float sBypass = 1.0f;
    float sChaos  = 0.0f;

    // Per-channel DSP state
    float srPhase[2]{};
    float heldSample[2]{};
    OnePole toneLP[2];
    OnePole toneHP[2];
    OnePole bassLP[2];
    OnePole subLP[2];
    SvFilter postLP[2];
    DcBlocker dcBlock[2];

    // Envelope follower & noise gate state
    float envFast = 0.0f;
    float envSlow = 0.0f;
    float gateGain = 1.0f;

    // Modulation LFO / S&H / Geiger-tube state
    float lfoPhase = 0.0f;
    float shValue = 0.0f;
    float falloutValue = 0.0f;
    float chaosRandTable = 0.0f;
    float chaosRandRate = 0.0f;
    int   chaosTick = 0;
    FastRng rng;

    // Control-rate update counter (recalculates filter g/k & exp curves every 16 samples)
    int ctrlCounter = 0;
    float cachedRateStep[2]{1.0f, 1.0f};
    float cachedFiltG = 0.95f;
    float cachedFiltK = 1.414f;
    float cachedGainLin = 4.0f;
    float cachedLevelLin = 0.8f;

    void init(float* sdramArena, size_t arenaFloats, float sampleRate) {
        sr = (sampleRate >= 22050.0f && sampleRate <= 192000.0f) ? sampleRate : 48000.0f;
        invSr = 1.0f / sr;
        tables = (sdramArena && arenaFloats >= kTotalFloats) ? sdramArena : nullptr;

        srPhase[0] = srPhase[1] = 0.0f;
        heldSample[0] = heldSample[1] = 0.0f;
        for (int c = 0; c < 2; ++c) {
            toneLP[c].reset();
            toneHP[c].reset();
            bassLP[c].reset();
            subLP[c].reset();
            postLP[c].reset();
            dcBlock[c].reset();
        }
        envFast = envSlow = 0.0f;
        gateGain = 1.0f;
        lfoPhase = 0.0f;
        shValue = 0.0f;
        falloutValue = 0.0f;
        chaosRandTable = 0.0f;
        chaosRandRate = 0.0f;
        chaosTick = 0;
        ctrlCounter = 0;
        rng.state = 0x51A9E3C7u;

        if (tables) {
            buildAllTables();
        }
    }

    // Generate all 252 authentic mathematical waveshaping tables into SDRAM.
    // Bank 0 (00-0F): Clean linear, soft tube & tape curves
    // Bank 1 (10-1F): Hard diodes, power-law & crossover crunch (14 = classic)
    // Bank 2 (20-2F): Organic sine wavefolds & Chebyshev harmonics (20-2B)
    // Bank 3 (30-3F): Full-wave & half-wave octave rectifiers
    // Bank 4 (40-4F): Multi-stage Buchla/Serge wavefolders
    // Bank 5 (50-5F): Uniform & nonlinear staircase quantizers
    // Bank 6 (60-6F): Multi-tier folding & saw-wrap synth buzz (63 = classic)
    // Bank 7 (70-7F): Velcro dead-zone & band-windowed gated fuzz
    // Bank 8 (80-8F): Bitwise AND / OR / XOR byte-logic curves
    // Bank 9 (90-9F): Gray code, nibble-swap & bit-reversed curves
    // Bank 10 (A0-AF): Comparator square-wave & PWM pulse trains
    // Bank 11 (B0-BF): Self-FM & ring-modulator transfer curves
    // Bank 12 (C0-CF): Quadratic & inverse-chirp harmonic curves
    // Bank 13 (D0-DF): Prime-modulo & quadratic byte-hash curves
    // Bank 14 (E0-EF): Logistic-map & Weierstrass fractal curves
    // Bank 15 (F0-FB): LFSR noise & hybrid Geiger meltdown curves
    void buildAllTables() {
        for (int t = 0; t < kTableCount; ++t) {
            float* dst = tables + size_t(t) * kTableSize;
            const int bank = t >> 4;
            const int sub  = t & 15;
            const float uSub = float(sub) / 15.0f;

            FastRng tableRng;
            tableRng.state = 0x9E3779B9u ^ uint32_t(t * 2654435761u + 17u);

            float peak = 0.001f;
            for (int i = 0; i < kTableSize; ++i) {
                const uint8_t b = uint8_t(i);
                const float x = (float(i) / 127.5f) - 1.0f; // [-1, +1]
                const float ax = std::fabs(x);
                const float sx = x < 0.0f ? -1.0f : 1.0f;
                float y = x;

                switch (bank) {
                    case 0: { // 00-0F: Clean linear, tube & asymmetric tape
                        if (sub == 0) {
                            y = x;
                        } else if (sub < 8) {
                            const float k = 1.2f + float(sub) * 0.55f;
                            y = std::tanh(k * x) / std::tanh(k);
                        } else {
                            const float k = 1.6f + float(sub - 8) * 0.55f;
                            const float bias = 0.12f + float(sub - 8) * 0.06f;
                            y = std::tanh(k * x + bias) - std::tanh(bias);
                        }
                        break;
                    }
                    case 1: { // 10-1F: Hard diodes, crossover notch, power-law
                        if (sub < 8) {
                            const float drv = 1.4f + float(sub) * 0.85f;
                            const float v = std::max(-1.0f, std::min(1.0f, x * drv));
                            if (sub & 1) {
                                // Subtle crossover notch + diode clip
                                y = v - 0.18f * std::sin(kPi * v);
                            } else {
                                y = v;
                            }
                        } else {
                            const float p = (sub < 12)
                                ? (0.30f + float(sub - 8) * 0.15f)
                                : (1.5f + float(sub - 12) * 0.65f);
                            y = sx * std::pow(ax, p);
                        }
                        break;
                    }
                    case 2: { // 20-2F: Organic sine folds & Chebyshev harmonics
                        if (sub < 8) {
                            const float k = 1.0f + float(sub) * 0.28f;
                            y = std::sin(k * 0.5f * kPi * x);
                        } else {
                            const int n = 2 + (sub - 8); // T2..T9
                            const float cheb = std::cos(float(n) * std::acos(std::max(-1.0f, std::min(1.0f, x))));
                            y = 0.45f * x + 0.55f * cheb;
                        }
                        break;
                    }
                    case 3: { // 30-3F: Full-wave & half-wave octave rectifiers
                        if (sub < 8) {
                            const float drv = 1.0f + float(sub) * 0.35f;
                            const float rect = 2.0f * std::fabs(std::tanh(drv * x)) - 1.0f;
                            y = (sub & 1) ? (0.7f * rect + 0.3f * x) : rect;
                        } else {
                            const float drv = 1.2f + float(sub - 8) * 0.5f;
                            const float pos = x > 0.0f ? std::tanh(drv * x) : -0.15f * std::tanh(drv * ax);
                            y = (sub & 1) ? -pos : (pos * 1.6f - 0.5f);
                        }
                        break;
                    }
                    case 4: { // 40-4F: Multi-stage Buchla/Serge wavefolders
                        const float g = 2.2f + float(sub) * 0.68f;
                        if (sub & 1) {
                            y = std::sin(g * x + 0.35f * std::sin(2.0f * g * x));
                        } else {
                            y = triangleFold(g * x);
                        }
                        break;
                    }
                    case 5: { // 50-5F: Uniform & non-uniform staircases (mid-riser so quiet sustains don't drop out)
                        if (sub < 8) {
                            static constexpr int steps[8] = {3, 4, 5, 6, 8, 10, 14, 20};
                            const float s = float(steps[sub]) * 0.5f;
                            y = (std::floor(x * s) + 0.5f) / s;
                        } else {
                            const float s = 3.0f + float(sub - 8) * 1.5f;
                            const float warped = sx * std::pow(ax, 0.55f);
                            y = (std::floor(warped * s) + 0.5f) / s;
                        }
                        break;
                    }
                    case 6: { // 60-6F: Multi-tier folding & sawtooth phase-wrap (63 = iconic)
                        if (sub < 8) {
                            const float k = 1.8f + float(sub) * 0.55f;
                            const float m = 1.0f + float(sub % 4) * 1.25f;
                            y = 0.65f * std::sin(k * kPi * x) + 0.35f * std::cos(m * kPi * x) * sx;
                        } else {
                            const float g = 1.5f + float(sub - 8) * 0.85f;
                            float w = std::fmod((x + 1.0f) * g, 2.0f);
                            if (w < 0.0f) w += 2.0f;
                            y = w - 1.0f;
                        }
                        break;
                    }
                    case 7: { // 70-7F: Velcro dead-zone & band-windowed gates
                        if (sub < 8) {
                            const float th = 0.12f + float(sub) * 0.075f;
                            if (ax < th) y = 0.0f;
                            else y = sx * std::tanh(3.5f * (ax - th) / (1.0f - th + 0.05f));
                        } else {
                            const float band = 0.25f + float(sub - 8) * 0.07f;
                            const float width = 0.14f;
                            if (std::fabs(ax - band) < width) y = -0.5f * x;
                            else y = std::tanh(2.5f * x);
                        }
                        break;
                    }
                    case 8: { // 80-8F: Bitwise byte-logic (XOR / AND / OR)
                        static constexpr uint8_t xorMasks[8] = {
                            0x55, 0xAA, 0x33, 0xCC, 0x0F, 0xF0, 0x69, 0x96
                        };
                        static constexpr uint8_t andMasks[8] = {
                            0xE0, 0xD5, 0xAA, 0xCC, 0x99, 0x77, 0xB6, 0xDB
                        };
                        uint8_t outB = (sub < 8) ? uint8_t(b ^ xorMasks[sub])
                                                 : uint8_t(b & andMasks[sub - 8]);
                        y = (float(outB) / 127.5f) - 1.0f;
                        break;
                    }
                    case 9: { // 90-9F: Gray code, nibble-swap & bit-reversal
                        uint8_t outB = b;
                        if (sub == 0) outB = uint8_t(b ^ (b >> 1));
                        else if (sub == 1) outB = uint8_t(((b & 0x0Fu) << 4) | ((b & 0xF0u) >> 4));
                        else if (sub == 2) outB = reverseBits8(b);
                        else if (sub < 8) {
                            const int rot = sub - 2; // 1..5
                            outB = uint8_t((b << rot) | (b >> (8 - rot)));
                        } else if (sub < 12) {
                            const uint8_t rev = reverseBits8(b);
                            const uint8_t mask = uint8_t(0x0Fu << (sub - 8));
                            outB = uint8_t((b & ~mask) | (rev & mask));
                        } else {
                            const uint8_t g = uint8_t(b ^ (b >> 1));
                            outB = uint8_t(reverseBits8(g) ^ uint8_t(0x3Cu * (sub - 11)));
                        }
                        y = (float(outB) / 127.5f) - 1.0f;
                        break;
                    }
                    case 10: { // A0-AF: Comparator square-wave & PWM pulse trains
                        if (sub < 8) {
                            const float k = 1.5f + float(sub) * 1.45f;
                            y = std::sin(k * kPi * x) >= 0.0f ? 0.92f : -0.92f;
                        } else {
                            const float k = 2.0f + float(sub - 8) * 1.3f;
                            const float duty = -0.45f + float(sub - 8) * 0.12f;
                            y = std::sin(k * kPi * x) >= duty ? 0.92f : -0.92f;
                        }
                        break;
                    }
                    case 11: { // B0-BF: Self-FM & ring-modulator curves
                        if (sub < 8) {
                            const float k = 2.0f + float(sub) * 0.9f;
                            const float idxFm = 1.0f + float(sub) * 0.55f;
                            y = std::sin(k * x + idxFm * std::sin(2.5f * k * x));
                        } else {
                            const float k = 2.0f + float(sub - 8) * 1.5f;
                            y = x * std::cos(k * kPi * x) * 1.4f;
                        }
                        break;
                    }
                    case 12: { // C0-CF: Quadratic & inverse-chirp harmonic curves
                        if (sub < 8) {
                            const float k = 2.0f + float(sub) * 1.6f;
                            y = std::sin(k * kPi * x * x) * sx;
                        } else {
                            const float k = 2.5f + float(sub - 8) * 1.4f;
                            y = std::sin(k * kPi * std::sqrt(ax)) * sx;
                        }
                        break;
                    }
                    case 13: { // D0-DF: Prime-modulo & quadratic byte-hash curves
                        if (sub < 8) {
                            static constexpr uint32_t primes[8] = {3, 5, 7, 11, 13, 19, 29, 37};
                            const uint8_t outB = uint8_t((uint32_t(b) * primes[sub]) & 0xFFu);
                            y = (float(outB) / 127.5f) - 1.0f;
                        } else {
                            const uint32_t s = uint32_t(sub - 7);
                            const uint8_t outB = uint8_t((((uint32_t(b) * uint32_t(b)) >> (s & 3u)) ^ (uint32_t(b) * (s * 3u + 1u))) & 0xFFu);
                            y = (float(outB) / 127.5f) - 1.0f;
                        }
                        break;
                    }
                    case 14: { // E0-EF: Logistic-map & Weierstrass fractals
                        if (sub < 8) {
                            float u = 0.05f + 0.90f * (float(i) / 255.0f);
                            const float r = 3.58f + uSub * 0.40f;
                            const int iters = 2 + (sub % 5);
                            for (int it = 0; it < iters; ++it) u = r * u * (1.0f - u);
                            y = 2.0f * u - 1.0f;
                        } else {
                            const float base = 2.0f + float(sub - 8) * 0.45f;
                            float sum = 0.0f;
                            float amp = 1.0f;
                            float freq = 1.0f;
                            for (int k = 0; k < 4; ++k) {
                                sum += amp * std::sin(freq * kPi * x);
                                amp *= 0.55f;
                                freq *= base;
                            }
                            y = sum * 0.55f;
                        }
                        break;
                    }
                    default: { // F0-FB: LFSR noise & hybrid Geiger meltdown
                        if (sub < 6) {
                            // Deterministic rough stepped chaos
                            const float r = tableRng.nextBipolar();
                            y = (sub & 1) ? (r >= 0.0f ? 0.9f : -0.9f) : r;
                        } else {
                            const uint8_t rev = reverseBits8(b);
                            const uint8_t mixB = uint8_t((rev ^ uint8_t(b * (sub + 3))) & 0xFFu);
                            const float chaos = (float(mixB) / 127.5f) - 1.0f;
                            const float sq = std::sin(float(sub + 4) * kPi * x * x) >= 0.0f ? 1.0f : -1.0f;
                            y = 0.6f * chaos + 0.4f * sq;
                        }
                        break;
                    }
                }

                y = fb::safe(y);
                dst[i] = y;
                const float ay = std::fabs(y);
                if (ay > peak) peak = ay;
            }

            // Normalize table peak to 0.95 for consistent loudness across all 252 tables
            const float norm = 0.95f / peak;
            for (int i = 0; i < kTableSize; ++i) {
                dst[i] = fb::clamp(dst[i] * norm, -1.0f, 1.0f);
            }
        }
    }

    // Lookup a single wavetable with smooth sub-sample interpolation
    inline float lookupTable(int tableIdx, float x) const {
        if (!tables) return x;
        int idx = tableIdx % kTableCount;
        if (idx < 0) idx += kTableCount;
        const float* tbl = tables + size_t(idx) * kTableSize;
        const float pos = fb::clamp((x * 0.5f + 0.5f) * 255.0f, 0.0f, 255.0f);
        const int i0 = int(pos);
        const int i1 = (i0 < 255) ? (i0 + 1) : 255;
        const float frac = pos - float(i0);
        return tbl[i0] + frac * (tbl[i1] - tbl[i0]);
    }

    // Bit-depth quantizer, 8-bit logical AND Bit Mask, or XOR/Fold
    inline float applyBitCrush(float x, float bitsParam, int mode) {
        const float clamped = fb::clamp(x, -1.0f, 1.0f);
        // Ultra-low -76 dB silence floor so idle stays quiet without ever cutting guitar sustains
        if (std::fabs(clamped) < 0.00015f) return 0.0f;

        if (mode == 0) {
            // Mode 0: Classic Bit Depth (1-bit at 0.0 -> 8-bit at ~0.85 -> 12-bit/clean at 1.0)
            if (bitsParam >= 0.96f) {
                reportedBits = 12.0f;
                return clamped;
            }
            const float bits = 1.0f + bitsParam * bitsParam * 7.5f + bitsParam * 1.5f;
            reportedBits = bits;
            if (bits <= 1.25f) {
                return clamped >= 0.0f ? 0.88f : -0.88f;
            }
            // Mid-riser quantization: no wide zero dead-zone, so quiet guitar sustains
            // stay crunchy and musical instead of cutting out to silence.
            const int bInt = int(bits);
            const float bFrac = bits - float(bInt);
            const float lvl0 = float(1 << std::min(bInt, 11));
            const float lvl1 = float(1 << std::min(bInt + 1, 11));
            const float levels = lvl0 + bFrac * (lvl1 - lvl0);
            const float half = levels * 0.5f;
            const float q = (std::floor(clamped * half) + 0.5f) / half;
            return fb::clamp(q, -1.0f, 1.0f);
        }

        // Convert bipolar [-1, 1] safely to unsigned 8-bit [0..255]
        const int qi = int(fb::clamp((clamped * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
        const uint8_t byteIn = uint8_t(qi);

        if (mode == 1) {
            // Mode 1: Authentic WMD Geiger Counter 8-bit Logical AND Bit Mask
            // Keep at least bit 7 (0x80) or bit 6 (0x40) active across most of the sweep
            // and compensate for cleared upper bits so masking glitches musically without
            // collapsing into -30 dB dropouts.
            int maskVal = int(fb::clamp(bitsParam, 0.0f, 1.0f) * 254.0f) + 1; // 1..255
            uint8_t mask = uint8_t(maskVal);
            // Ensure at least one of the top two bits stays live above 10% knob so volume holds
            if (bitsParam > 0.10f && (mask & 0xC0u) == 0) {
                mask |= 0x80u;
            }
            reportedMask = mask;
            reportedBits = 8.0f;
            const uint8_t masked = uint8_t(byteIn & mask);
            const uint8_t zeroRef = uint8_t(0x80u & mask);
            const float span = std::max(float(mask) * 0.5f, 32.0f);
            const float out = float(int(masked) - int(zeroRef)) / span;
            return fb::clamp(out, -1.0f, 1.0f);
        }

        // Mode 2: Bitwise XOR / Fold corruption
        const uint8_t xorMask = uint8_t(int(fb::clamp(1.0f - bitsParam, 0.0f, 1.0f) * 255.0f));
        reportedMask = xorMask;
        reportedBits = 8.0f;
        const uint8_t xored = uint8_t(byteIn ^ xorMask);
        const uint8_t zeroRef = uint8_t(0x80u ^ xorMask);
        const float out = float(int(xored) - int(zeroRef)) * (1.0f / 127.5f);
        return fb::clamp(out, -1.0f, 1.0f);
    }

    inline void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        // 1. Smooth parameters (cheap 1-pole, ~5 ms)
        const float sm = 0.004f;
        sRate   += sm * (fb::clamp(p.sampleRate) - sRate);
        sBits   += sm * (fb::clamp(p.bitDepth)   - sBits);
        sMix    += sm * (fb::clamp(p.mix)        - sMix);
        sTable  += sm * (fb::clamp(p.waveTable)  - sTable);
        sGain   += sm * (fb::clamp(p.gain)       - sGain);
        sLevel  += sm * (fb::clamp(p.level)      - sLevel);
        sTone   += sm * (fb::clamp(p.tone)       - sTone);
        sFilt   += sm * (fb::clamp(p.filterCut)  - sFilt);
        sRes    += sm * (fb::clamp(p.filterRes)  - sRes);
        sMorph  += sm * (fb::clamp(p.morph)      - sMorph);
        sGate   += sm * (fb::clamp(p.gate)       - sGate);
        sSpread += sm * (fb::clamp(p.spread)     - sSpread);

        const float targetBypass = p.engaged ? 1.0f : 0.0f;
        sBypass += 0.008f * (targetBypass - sBypass);
        if (std::fabs(sBypass - targetBypass) < 0.0005f) sBypass = targetBypass;

        const float targetChaos = p.chaosActive ? 1.0f : 0.0f;
        sChaos += 0.01f * (targetChaos - sChaos);

        // Snap mix endpoints so dry never leaks at 100% wet or wet at 0%
        float mixEff = sMix;
        if (mixEff > 0.995f) mixEff = 1.0f;
        else if (mixEff < 0.005f) mixEff = 0.0f;

        // 2. Input envelope follower & soft-knee noise gate
        const float monoIn = 0.5f * (inL + inR);
        const float absIn = std::fabs(monoIn);
        envFast += (absIn > envFast ? 0.02f : 0.00018f) * (absIn - envFast);
        envSlow += 0.00012f * (absIn - envSlow);

        // Gate threshold calibrated for real guitar levels (-35 to -15 dBFS):
        // 0.0 = off, 0.5 = subtle hum cleanup, 1.0 = aggressive Velcro choking (~0.025).
        const float gateThresh = sGate * sGate * 0.025f;
        float gateTarget = 1.0f;
        if (sGate > 0.02f && envFast < gateThresh) {
            const float ratio = envFast / (gateThresh + 1e-6f);
            gateTarget = ratio * ratio; // smooth quadratic knee instead of hard cliff
        }
        gateGain += (gateTarget > gateGain ? 0.025f : 0.0005f) * (gateTarget - gateGain);

        // 3. Modulation engine (LFO / Stepped S&H / Geiger Poisson clicks)
        const float modHz = 0.08f + p.modRate * p.modRate * 18.0f;
        lfoPhase += modHz * invSr;
        if (lfoPhase >= 1.0f) {
            lfoPhase -= 1.0f;
            shValue = rng.nextBipolar();
        }
        float modVal = 0.0f;
        if (p.modShape == 0) {
            // Smooth triangle
            modVal = 1.0f - 4.0f * std::fabs(lfoPhase - 0.5f);
        } else if (p.modShape == 1) {
            // Stepped S&H
            modVal = shValue;
        } else {
            // Geiger-tube random bursts (Poisson clicks that decay quickly)
            const float triggerProb = (0.5f + p.modRate * 14.0f) * invSr;
            if (rng.nextUnipolar() < triggerProb) {
                falloutValue = rng.nextBipolar();
            } else {
                falloutValue *= 0.9965f;
            }
            modVal = falloutValue;
        }
        currentMod = modVal;

        // Chaos meltdown random scatter timer (~14 Hz)
        if (p.chaosActive && p.chaosTarget == 2) {
            if (++chaosTick >= int(sr / 14.0f)) {
                chaosTick = 0;
                chaosRandTable = rng.nextUnipolar();
                chaosRandRate = rng.nextUnipolar() * 0.55f;
            }
        } else {
            chaosTick = 0;
        }

        // 4. Compute effective modulated targets (control-rate every 16 samples)
        const float envBipolar = (p.envDepth - 0.5f) * 2.0f; // [-1, +1]
        const float envMod = fb::clamp(envFast * 3.2f, 0.0f, 1.0f) * envBipolar;

        float effRate = sRate
            + (p.modToRate - 0.5f) * 1.4f * modVal
            + envMod * 0.45f;
        float effBits = sBits
            + (p.modToBits - 0.5f) * 1.4f * modVal;
        float effFilt = sFilt
            + (p.modToFilt - 0.5f) * 1.4f * modVal
            + envMod * 0.55f;
        float effTablePos = sTable * float(kTableCount - 1)
            + float(p.tableOffset)
            + (p.modToTable - 0.5f) * 96.0f * modVal
            + envMod * 36.0f;

        // Apply Right-Footswitch Chaos target
        if (sChaos > 0.001f) {
            if (p.chaosTarget == 0) {
                // Table Jump: +64 tables + drop sample rate by 45%
                effTablePos += 64.0f * sChaos;
                effRate -= 0.45f * sChaos;
            } else if (p.chaosTarget == 1) {
                // 1-Bit Freeze Crush: slam bits to 1-bit + low rate + resonant filter
                effBits *= (1.0f - sChaos);
                effRate = effRate * (1.0f - 0.72f * sChaos) + 0.14f * sChaos;
                effFilt = effFilt * (1.0f - 0.35f * sChaos) + 0.42f * sChaos;
            } else {
                // Geiger Meltdown: rapid random table & rate scatter
                effTablePos += chaosRandTable * 180.0f * sChaos;
                effRate = effRate * (1.0f - 0.65f * sChaos) + chaosRandRate * sChaos;
                effBits *= (1.0f - 0.55f * sChaos);
            }
        }

        effRate = fb::clamp(effRate, 0.0f, 1.0f);
        effBits = fb::clamp(effBits, 0.0f, 1.0f);
        effFilt = fb::clamp(effFilt, 0.0f, 1.0f);

        // Wrap table index cleanly into [0, 251]
        while (effTablePos < 0.0f) effTablePos += float(kTableCount);
        while (effTablePos >= float(kTableCount)) effTablePos -= float(kTableCount);
        const int tableIdxL = int(effTablePos) % kTableCount;
        activeTableIndex = tableIdxL;

        if (++ctrlCounter >= 16) {
            ctrlCounter = 0;

            // Sample rate: 280 Hz (0.0) -> 48,000 Hz (1.0) on musical log curve
            // 280 * (sr / 280)^effRate
            const float rateHz = (effRate >= 0.985f)
                ? sr
                : (280.0f * std::pow(sr / 280.0f, effRate));
            reportedRateHz = rateHz;
            cachedRateStep[0] = fb::clamp(rateHz * invSr, 200.0f * invSr, 1.0f);
            // Stereo spread offsets R sample clock up to +/- 18%
            const float spreadDetune = 1.0f - sSpread * 0.18f;
            cachedRateStep[1] = (effRate >= 0.985f)
                ? 1.0f
                : fb::clamp(cachedRateStep[0] * spreadDetune, 200.0f * invSr, 1.0f);

            // Post low-pass filter: 180 Hz -> 18,000 Hz
            const float cutHz = 180.0f * std::pow(100.0f, effFilt);
            const float wc = fb::clamp(cutHz * invSr, 0.002f, 0.44f);
            cachedFiltG = std::tan(kPi * wc);
            const float q = 0.707f + sRes * sRes * 6.5f;
            cachedFiltK = 1.0f / q;

            // High-gain analog input preamp: 2.0x (+6 dB) -> 14x (+23 dB at noon) -> 90x (+39 dB)
            // Matches real WMD Geiger Counter preamp headroom so passive guitar sustains cleanly.
            cachedGainLin = 2.0f * std::pow(45.0f, sGain);

            // Master output level: 0.0 -> 1.35x (noon ~ 0.68x unity-matched)
            cachedLevelLin = sLevel * 1.35f;
        }

        // Stereo table offset when Spread > 0 (0..4 tables offset on R)
        const int tableOffsetR = int(sSpread * 4.0f + 0.01f);
        const int tableIdxR = (tableIdxL + tableOffsetR) % kTableCount;

        // Preamp tone coefficients (cheap constant 1-poles)
        const float lpA = fb::clamp(280.0f * kTwoPi * invSr, 0.001f, 0.5f);
        const float hpA = fb::clamp(1400.0f * kTwoPi * invSr, 0.001f, 0.8f);
        const float bassA = fb::clamp(140.0f * kTwoPi * invSr, 0.001f, 0.3f);
        const float subA = fb::clamp(240.0f * kTwoPi * invSr, 0.001f, 0.3f);

        float dry[2] = {inL, inR};
        float wet[2] = {0.0f, 0.0f};

        for (int c = 0; c < 2; ++c) {
            // If Spread == 0, process identical mono sum for authentic classic pedal feel
            const float xIn = (sSpread < 0.01f) ? monoIn : dry[c];

            // --- Stage 1: High-Gain Analog Input Preamp + Tone / Tone Defeat ---
            float pre = xIn * gateGain * cachedGainLin;

            if (p.toneMode == 0) {
                // Tone On: passive tilt stack with authentic mild insertion drop
                const float lo = toneLP[c].process(pre, lpA);
                const float hi = pre - toneHP[c].process(pre, hpA);
                const float mid = pre - lo - hi;
                const float tilt = lo * (1.35f - sTone * 0.95f)
                                 + mid * 0.55f
                                 + hi * (0.40f + sTone * 1.15f);
                pre = tilt * 0.82f;
            } else if (p.toneMode == 1) {
                // Tone Defeat: hot, uncolored direct punch (+3 dB hotter into ADC)
                pre *= 1.25f;
            } else {
                // Bass Boost: thick low shelf before saturation
                const float sub = bassLP[c].process(pre, bassA);
                pre = pre * 0.95f + sub * (0.85f + (1.0f - sTone) * 0.75f);
            }

            // Asymmetric analog op-amp soft clipping (brickwalls at high Gain)
            const float preampOut = fastTanh(pre + 0.06f * sGain) - fastTanh(0.06f * sGain);

            // --- Stage 2: Sample-Rate Reducer (zero-order S&H down to ~280 Hz) ---
            float sampled = preampOut;
            if (effRate < 0.985f) {
                srPhase[c] += cachedRateStep[c];
                if (srPhase[c] >= 1.0f) {
                    srPhase[c] -= std::floor(srPhase[c]);
                    heldSample[c] = preampOut;
                }
                sampled = heldSample[c];
            } else {
                heldSample[c] = preampOut;
            }

            // --- Stage 3 & 4: Bit Crush / Mask + 252-Table Mathematical Waveshaper ---
            float shaped = sampled;
            const int tIdx = (c == 0) ? tableIdxL : tableIdxR;

            if (p.bitOrder == 1 || p.bitOrder == 2) {
                // Pre-Table bit crush/mask
                shaped = applyBitCrush(shaped, effBits, p.bitMode);
            }

            // Wavetable lookup + optional Morph to adjacent table (Geiger Counter Pro)
            float w0 = lookupTable(tIdx, shaped);
            if (sMorph > 0.005f) {
                const float w1 = lookupTable((tIdx + 1) % kTableCount, shaped);
                w0 += sMorph * (w1 - w0);
            }
            shaped = w0;

            if (p.bitOrder == 0 || p.bitOrder == 2) {
                // Post-Table bit crush/mask (classic default)
                shaped = applyBitCrush(shaped, effBits, p.bitMode);
            }

            // DC blocker removes offset from asymmetric/rectified/masked tables
            shaped = dcBlock[c].process(shaped);

            // --- Stage 5: End-of-Chain Resonant Low-Pass Filter (Geiger Counter Pro) ---
            if (effFilt < 0.985f || sRes > 0.05f) {
                shaped = postLP[c].processLP(shaped, cachedFiltG, cachedFiltK);
            }

            // Gentle level-matching ceiling so wild tables match the other bundle effects
            // Keeps quiet clean playing dynamic while taming full-rail square/folded waves
            const float leveled = fastTanh(shaped * 0.85f) * 0.44f;

            // --- Stage 6: Mix Source (Dry / Preamp / Clean Sub) ---
            float blendRef = dry[c];
            if (p.mixSource == 1) {
                // Geiger Counter Pro DRY OFF: blend hot analog preamp with digital chaos
                blendRef = preampOut * 0.45f;
            } else if (p.mixSource == 2) {
                // Clean Sub: low-passed dry fundamental below 240 Hz
                blendRef = subLP[c].process(dry[c], subA) * 1.10f;
            }

            const float mixed = blendRef * (1.0f - mixEff) + leveled * mixEff;
            wet[c] = fastTanh(mixed * cachedLevelLin * 0.85f) * 0.88f;
        }

        // Smooth click-free bypass crossfade
        outL = fb::safe(inL * (1.0f - sBypass) + wet[0] * sBypass);
        outR = fb::safe(inR * (1.0f - sBypass) + wet[1] * sBypass);
    }
};

} // namespace hhbitfallout
