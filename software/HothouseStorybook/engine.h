#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "../shared/dsp.h"
#include "../shared/fast-math.h"

namespace hhstorybook {

// SDRAM arena layout (all large stereo buffers live in external SDRAM):
// - Post Tape Mod stereo delay:   4,800 frames * 2 =  9,600 floats (100 ms @ 48 kHz)
// - Stutter / Echo / Brake ring: 48,000 frames * 2 = 96,000 floats (1.0 s @ 48 kHz)
// - Stereo pitch-shifter ring:    4,096 frames * 2 =  8,192 floats (~85 ms @ 48 kHz)
// Total: 113,792 floats (~455 KB in SDRAM).
static constexpr size_t kTapeFrames  = 4800;
static constexpr size_t kEchoFrames  = 48000;
static constexpr size_t kPitchFrames = 4096;
static constexpr size_t kTotalFloats = (kTapeFrames + kEchoFrames + kPitchFrames) * 2;

struct Params {
    // Page 0 (Up · Main — Standardized 6-knob Hothouse Main layout)
    float sampleRate  = 0.00f; // Knob 1 (Rate):   0 = 48 kHz clean (EH Storybook) -> 1 = 1.5 kHz aliasing
    float vhsDecay    = 0.24f; // Knob 2 (Decay):  0 = short -> 1 = long (EH Storybook = 30/127 = 0.24)
    float mix         = 1.00f; // Knob 3 (Mix):    0 = dry -> 1 = 100% wet (Standard Knob 3; EH = 127/127)
    float filterCut   = 0.39f; // Knob 4 (Filter): Post 24 dB Ladder cutoff (EH = 50/127 = 0.39 -> ~1.35 kHz)
    float warble      = 0.19f; // Knob 5 (Warble): Post Tape Mod Wow (EH = 24/127 = 0.19)
    float level       = 0.55f; // Knob 6 (Level):  Output level (Standard Knob 6; unity at 0.50, +9 dB at 1.0)

    // Page 1 (Center · Shape)
    float bitDepth    = 0.31f; // Knob 1: Bit reduction (EH = 87/127 bits -> 31% crush, gentle vintage sheen)
    float resonance   = 0.43f; // Knob 2: Post 24 dB Ladder Resonance (EH = 55/127 = 0.43)
    float vhsMix      = 0.29f; // Knob 3: VHS Reverb / Delay Mix (EH = 37/127 = 0.29)
    float vhsSpeed    = 0.76f; // Knob 4: VHS Play Speed (0 = 25% slow/aliased -> 1 = 100%; EH = 97/127 = 0.76)
    float microTune   = 0.00f; // Knob 5: Lo-Fi Pitch detune / ±1 Oct shimmer blend (EH = 0.00)
    float delayTime   = 0.42f; // Knob 6: VHS Delay base time (60 ms .. 900 ms; overridable by Tap Tempo)

    // Page 2 (Down · Tape & Presets)
    float flutter     = 0.07f; // Knob 1: Post Tape Mod Flutter (EH = 9/127 = 0.07)
    float noiseFloor  = 0.38f; // Knob 2: Pre-Filter White Noise into Post Ladder (EH = 48/127 = 37.8%)
    float dustLevel   = 0.21f; // Knob 3: Pre Vinyl Preamp Dust Level (EH = 27/127 = 0.21)
    float preampGain  = 0.13f; // Knob 4: Pre Vinyl / Tube Preamp Gain (EH = 17/127 = 0.13)
    float tapeTone    = 0.46f; // Knob 5: Post Tape Mod Highs/Lows rolloff (EH = Highs 50%, Lows 38%)
    float stereoWidth = 0.22f; // Knob 6: Stereo width (EH = intimate 0.22 -> Side/Mid ~0.13)

    // 6 independent 3-way toggles (2 per page)
    int preampMode  = 2; // Page 0 Mid:   0 = Tube,     1 = Clean,     2 = Vinyl (EH = 77 -> Vinyl)
    int ambMode     = 0; // Page 0 Right: 0 = VHS Verb, 1 = Tape Room, 2 = VHS Delay (EH = 86 -> VHS Verb)
    int pitchMode   = 1; // Page 1 Mid:   0 = +1 Oct,   1 = Lo-Fi,     2 = -1 Oct (EH = 107 -> Lo-Fi)
    int envMode     = 1; // Page 1 Right: 0 = +Sweep,   1 = Static,    2 = -Duck (EH = Static)
    int dustAmt     = 2; // Page 2 Mid:   0 = Light,    1 = Medium,    2 = Heavy (EH = 86 -> Heavy)
    int holdMode    = 0; // Page 2 Right: 0 = Stutter,  1 = Brake,     2 = Drift Brake (EH = 37 -> Stutter)

    // Performance / runtime state
    bool engaged    = true;
    bool holdActive = false; // Page 0 Right footswitch (Hold Modifier: Random Stutter / Tape Brake / Drift Brake)
    bool freeze     = false; // Page 1 Right footswitch (momentary VHS Reverb Freeze)
    bool hasTapTempo = false;
    float tapSeconds = 0.42f; // Tap Tempo override for VHS Delay base time (Center · Shape Left footswitch)
};

namespace detail {

inline float mapExp(float norm, float minV, float maxV) {
    return fb::fastMapExp(norm, minV, maxV);
}

inline float softClip(float x) {
    if (!(x == x)) return 0.0f;
    if (x >= 1.5f) return 1.0f;
    if (x <= -1.5f) return -1.0f;
    return x - (4.0f / 27.0f) * x * x * x;
}

inline float readLinearMono(const float* buf, int len, float pos) {
    if (len <= 1) return buf[0];
    while (pos < 0.0f) pos += float(len);
    while (pos >= float(len)) pos -= float(len);
    int i0 = int(pos);
    if (i0 < 0) i0 = 0;
    if (i0 >= len) i0 = len - 1;
    const int i1 = (i0 + 1 < len) ? (i0 + 1) : 0;
    const float frac = pos - float(i0);
    return buf[i0] + (buf[i1] - buf[i0]) * frac;
}

inline void readCubicStereo(const float* buf, int frames, float pos, float& outL, float& outR) {
    if (frames <= 4) {
        outL = buf[0];
        outR = buf[1];
        return;
    }
    while (pos < 0.0f) pos += float(frames);
    while (pos >= float(frames)) pos -= float(frames);
    int i1 = int(pos);
    if (i1 < 0) i1 = 0;
    if (i1 >= frames) i1 = frames - 1;
    const float t = pos - float(i1);
    const int i0 = (i1 > 0) ? (i1 - 1) : (frames - 1);
    int i2 = i1 + 1; if (i2 >= frames) i2 -= frames;
    int i3 = i2 + 1; if (i3 >= frames) i3 -= frames;

    auto interp = [t](float y0, float y1, float y2, float y3) {
        const float a0 = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
        const float a1 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float a2 = -0.5f * y0 + 0.5f * y2;
        return ((a0 * t + a1) * t + a2) * t + y1;
    };
    outL = interp(buf[i0 * 2],     buf[i1 * 2],     buf[i2 * 2],     buf[i3 * 2]);
    outR = interp(buf[i0 * 2 + 1], buf[i1 * 2 + 1], buf[i2 * 2 + 1], buf[i3 * 2 + 1]);
}

inline void readLinearStereo(const float* buf, int frames, float pos, float& outL, float& outR) {
    if (frames <= 1) {
        outL = buf[0];
        outR = buf[1];
        return;
    }
    while (pos < 0.0f) pos += float(frames);
    while (pos >= float(frames)) pos -= float(frames);
    int i0 = int(pos);
    if (i0 < 0) i0 = 0;
    if (i0 >= frames) i0 = frames - 1;
    const int i1 = (i0 + 1 < frames) ? (i0 + 1) : 0;
    const float frac = pos - float(i0);
    outL = buf[i0 * 2]     + (buf[i1 * 2]     - buf[i0 * 2])     * frac;
    outR = buf[i0 * 2 + 1] + (buf[i1 * 2 + 1] - buf[i0 * 2 + 1]) * frac;
}

// Meris-inspired 24 dB/oct Resonant ZDF Ladder Lowpass Filter.
// Clean linear internal stages with soft-limited resonance feedback and gentle bass preservation.
// Injecting white noise directly into this filter reproduces the exact flat-below-cutoff,
// warm-resonant-midrange, steep-24dB-rolloff spectrum measured on Emily Hopkins' EH STORYBOOK.
struct LadderFilter {
    float s[4]{};

    void reset() {
        s[0] = s[1] = s[2] = s[3] = 0.0f;
    }

    float process(float x, float a, float k, float invDen, float bassComp) {
        const float S = a * a * a * s[0] + a * a * s[1] + a * s[2] + s[3];
        const float xin = x * bassComp;
        float u = (xin - k * softClip(S * 1.10f)) * invDen;
        for (int i = 0; i < 4; ++i) {
            const float v = (u - s[i]) * a;
            const float y = v + s[i];
            s[i] = y + v;
            u = y;
        }
        return fb::clamp(u, -2.8f, 2.8f);
    }
};

// Meris Vinyl Preamp spinning-record dust, groove warmth & surface sparkle generator.
// Outputs two complementary layers:
//   - preL/preR:  woody low-mid pops, groove warmth & 33.3 RPM platter swish (enters Preamp/Reverb/Tape Mod)
//   - airL/airR:  delicate crisp surface micro-ticks, dust clusters & soft paper scuffs (breathes lightly post-filter
//                 so vinyl dust stays tactile and alive even when the 24 dB Ladder Filter is dark at ~1 kHz!)
struct VinylDustGen {
    fb::Random rngL{0};
    fb::Random rngR{0};
    float platterPhase = 0.0f;
    float grooveWander = 0.0f, grooveTarget = 0.0f;
    float clusterDensity = 0.0f, clusterTarget = 0.0f;
    int clusterHold = 0;
    float popEnvL = 0.0f, popEnvR = 0.0f;
    float popSignL = 0.0f, popSignR = 0.0f;
    float popTiltL = 0.0f, popTiltR = 0.0f;
    float bp1L = 0.0f, bp2L = 0.0f;
    float bp1R = 0.0f, bp2R = 0.0f;
    float tickEnvL = 0.0f, tickEnvR = 0.0f;
    float tickHpL = 0.0f, tickHpR = 0.0f;
    float tickLpL = 0.0f, tickLpR = 0.0f;
    float scuffEnv = 0.0f;
    float scuffBp = 0.0f;
    float rumbleLp = 0.0f;

    void reset() {
        rngL.state = 0x13572468u;
        rngR.state = 0x86427531u;
        platterPhase = 0.0f;
        grooveWander = grooveTarget = 0.0f;
        clusterDensity = clusterTarget = 0.85f;
        clusterHold = 0;
        popEnvL = popEnvR = 0.0f;
        popSignL = popSignR = 1.0f;
        popTiltL = popTiltR = 0.24f;
        bp1L = bp2L = bp1R = bp2R = 0.0f;
        tickEnvL = tickEnvR = 0.0f;
        tickHpL = tickHpR = tickLpL = tickLpR = 0.0f;
        scuffEnv = scuffBp = 0.0f;
        rumbleLp = 0.0f;
    }

    void process(float dustLevel, int dustAmt, float sr,
                 float& preL, float& preR, float& airL, float& airR) {
        if (dustLevel <= 0.005f) {
            preL = preR = airL = airR = 0.0f;
            return;
        }
        const float wL = rngL.next() * 2.0f - 1.0f;
        const float wR = rngR.next() * 2.0f - 1.0f;

        // Physical 33.3 RPM vinyl rotation (0.555 Hz) + drifting dust-cluster patches on the record
        platterPhase += 0.555f / sr;
        if (platterPhase >= 1.0f) platterPhase -= 1.0f;
        if (--clusterHold <= 0) {
            clusterHold   = int(sr * (0.18f + 0.65f * rngL.next()));
            clusterTarget = 0.25f + 1.85f * rngR.next() * rngR.next();
            grooveTarget  = rngL.next() * 2.0f - 1.0f;
        }
        const float cSmooth = fb::fastOnePoleHz(1.4f, sr);
        clusterDensity += cSmooth * (clusterTarget - clusterDensity);
        grooveWander   += cSmooth * (grooveTarget  - grooveWander);

        const float rotSin = fb::fastSinTurn(platterPhase);
        const float swish  = 0.60f + 0.40f * rotSin;
        // Subtle groove-position stereo drift as the needle tracks imperfections
        const float panL = 0.56f + 0.36f * fb::fastSinTurn(platterPhase + 0.18f * grooveWander);
        const float panR = 1.24f - panL;

        // Dust Amt: 0=Light, 1=Medium, 2=Heavy (EH STORYBOOK uses Heavy = 86/127!)
        const float densityScale = (dustAmt == 0) ? 0.38f : (dustAmt == 1 ? 1.0f : 2.45f);
        const float prob = (0.00024f + dustLevel * 0.00058f) * densityScale * swish * clusterDensity * (48000.0f / sr);

        // 1. Woody resonant vinyl pops with varied pitch/character per pop
        if (rngL.next() < prob) {
            popEnvL  = std::min(1.0f, popEnvL + 0.34f + 0.66f * rngL.next() * rngL.next());
            popSignL = (rngR.next() > 0.5f) ? 1.0f : -1.0f;
            popTiltL = 0.13f + 0.26f * rngL.next();
        }
        if (rngR.next() < prob) {
            popEnvR  = std::min(1.0f, popEnvR + 0.34f + 0.66f * rngR.next() * rngR.next());
            popSignR = (rngL.next() > 0.5f) ? 1.0f : -1.0f;
            popTiltR = 0.13f + 0.26f * rngR.next();
        }
        // 2. Crisp delicate surface micro-ticks (appear in organic clusters as record rotates)
        if (rngL.next() < prob * 3.1f) tickEnvL = std::min(1.0f, tickEnvL + 0.28f + 0.72f * rngL.next() * rngL.next());
        if (rngR.next() < prob * 3.1f) tickEnvR = std::min(1.0f, tickEnvR + 0.28f + 0.72f * rngR.next() * rngR.next());
        // 3. Occasional soft rhythmic groove scuff (~45 ms warm brush)
        if (rngL.next() < prob * 0.24f) scuffEnv = std::min(1.0f, scuffEnv + 0.62f);

        popEnvL  *= 0.88f;
        popEnvR  *= 0.88f;
        tickEnvL *= 0.74f;
        tickEnvR *= 0.74f;
        scuffEnv *= 0.9978f;

        const float rawPopL = popEnvL * popSignL * (0.55f + 0.45f * wL);
        const float rawPopR = popEnvR * popSignR * (0.55f + 0.45f * wR);
        bp1L += popTiltL * (rawPopL - bp1L);
        bp2L += 0.05f * (bp1L - bp2L);
        bp1R += popTiltR * (rawPopR - bp1R);
        bp2R += 0.05f * (bp1R - bp2R);
        const float woodyL = bp1L - bp2L;
        const float woodyR = bp1R - bp2R;

        // Band-shaped crisp surface ticks (~1.8 - 5.5 kHz, warm-crisp never harsh digital aliasing)
        const float rawTickL = tickEnvL * wL;
        const float rawTickR = tickEnvR * wR;
        tickHpL += 0.22f * (rawTickL - tickHpL);
        tickHpR += 0.22f * (rawTickR - tickHpR);
        tickLpL += 0.52f * ((rawTickL - tickHpL) - tickLpL);
        tickLpR += 0.52f * ((rawTickR - tickHpR) - tickLpR);

        // Soft paper/groove scuff + living 33.3 RPM needle-in-groove rotational swish
        const float rawScuff = (scuffEnv * 0.90f + 0.16f * swish) * ((wL + wR) * 0.5f);
        scuffBp += 0.14f * (rawScuff - scuffBp);
        rumbleLp += 0.009f * ((wL + wR) * 0.5f - rumbleLp);

        // Presence-friendly curve so 21% Dust Level (EH Storybook) is clearly tactile while 100% stays musical
        const float g = fb::fastPow(dustLevel, 0.72f);
        // Pre-filter warm vinyl body (echoes & warbles through VHS Reverb + Tape Mod!)
        preL = (woodyL * panL * 1.25f + scuffBp * 0.40f + rumbleLp * 0.18f * swish) * g * 1.45f;
        preR = (woodyR * panR * 1.25f + scuffBp * 0.40f + rumbleLp * 0.18f * swish) * g * 1.45f;
        // Post-filter delicate crisp surface dust (clearly audible even through a dark ~1 kHz ladder!)
        airL = softClip((tickLpL * panL * 1.15f + woodyL * 0.34f + scuffBp * 0.28f * swish) * g * 0.92f);
        airR = softClip((tickLpR * panR * 1.15f + woodyR * 0.34f + scuffBp * 0.28f * swish) * g * 0.92f);
    }
};

// Fast internal-SRAM allpass diffuser
template <int N>
struct Allpass {
    float buf[N]{};
    int idx = 0;

    void reset() {
        for (int i = 0; i < N; ++i) buf[i] = 0.0f;
        idx = 0;
    }

    float process(float x, float g) {
        const float d = buf[idx];
        const float y = -g * x + d;
        buf[idx] = fb::safe(x + g * y);
        if (++idx >= N) idx = 0;
        return y;
    }
};

// Variable Play-Speed VHS Stereo Reverb in fast internal SRAM (~36 KB).
// Mirrors Ottobit X's VHS REVERB Play Speed:
// - Play Speed runs the entire reverb tank at a variable fractional clock rate (0.25x .. 1.00x).
// - At EH STORYBOOK's exact Play Speed = 0.76 (97/127), the tank stretches 1.32x longer with
//   warm ~36.5 kHz vintage VHS clock character; sweeping Play Speed live pitch-glides the trails!
struct SramVarispeedVhsReverb {
    Allpass<227> apL1;
    Allpass<331> apL2;
    Allpass<263> apR1;
    Allpass<389> apR2;

    static constexpr int kLen0 = 1429;
    static constexpr int kLen1 = 1787;
    static constexpr int kLen2 = 2143;
    static constexpr int kLen3 = 2557;

    float d0[kLen0]{};
    float d1[kLen1]{};
    float d2[kLen2]{};
    float d3[kLen3]{};
    int w0 = 0, w1 = 0, w2 = 0, w3 = 0;
    float lp0 = 0.0f, lp1 = 0.0f, lp2 = 0.0f, lp3 = 0.0f;
    float hp0 = 0.0f, hp1 = 0.0f, hp2 = 0.0f, hp3 = 0.0f;
    float modPhaseA = 0.0f;
    float modPhaseB = 0.0f;

    // Fractional variable-clock state for Ottobit X Play Speed!
    float clockPhase = 0.0f;
    float prevOutL = 0.0f, prevOutR = 0.0f;
    float currOutL = 0.0f, currOutR = 0.0f;

    void reset() {
        apL1.reset(); apL2.reset(); apR1.reset(); apR2.reset();
        std::memset(d0, 0, sizeof(d0));
        std::memset(d1, 0, sizeof(d1));
        std::memset(d2, 0, sizeof(d2));
        std::memset(d3, 0, sizeof(d3));
        w0 = w1 = w2 = w3 = 0;
        lp0 = lp1 = lp2 = lp3 = 0.0f;
        hp0 = hp1 = hp2 = hp3 = 0.0f;
        modPhaseA = 0.0f;
        modPhaseB = 0.25f;
        clockPhase = 0.0f;
        prevOutL = prevOutR = currOutL = currOutR = 0.0f;
    }

    void tickTank(float inL, float inR, float decayNorm, float dampHz,
                  bool roomMode, bool freeze, float sr) {
        modPhaseA += 0.34f / sr;
        modPhaseB += 0.57f / sr;
        if (modPhaseA >= 1.0f) modPhaseA -= 1.0f;
        if (modPhaseB >= 1.0f) modPhaseB -= 1.0f;

        const float depthSamps = roomMode ? 1.6f : 3.2f;
        const float m0 = fb::fastSinTurn(modPhaseA) * depthSamps;
        const float m1 = fb::fastCosTurn(modPhaseA) * depthSamps * 0.9f;
        const float m2 = fb::fastSinTurn(modPhaseB) * depthSamps * 0.85f;
        const float m3 = fb::fastCosTurn(modPhaseB) * depthSamps;

        const float feed = freeze ? 0.0f : 1.0f;
        const float diffG1 = roomMode ? 0.45f : 0.56f;
        const float diffG2 = roomMode ? 0.40f : 0.52f;
        const float diffL = apL2.process(apL1.process(inL * feed, diffG1), diffG2);
        const float diffR = apR2.process(apR1.process(inR * feed, diffG1 * 0.96f), diffG2 * 0.96f);

        const float scale = roomMode ? 0.62f : 1.0f;
        const float r0 = readLinearMono(d0, kLen0, float(w0) - float(kLen0 - 16) * scale + m0);
        const float r1 = readLinearMono(d1, kLen1, float(w1) - float(kLen1 - 16) * scale + m1);
        const float r2 = readLinearMono(d2, kLen2, float(w2) - float(kLen2 - 16) * scale + m2);
        const float r3 = readLinearMono(d3, kLen3, float(w3) - float(kLen3 - 16) * scale + m3);

        const float h0 = 0.5f * ( r0 + r1 + r2 + r3);
        const float h1 = 0.5f * ( r0 - r1 + r2 - r3);
        const float h2 = 0.5f * ( r0 + r1 - r2 - r3);
        const float h3 = 0.5f * ( r0 - r1 - r2 + r3);

        // At Decay = 0.24 (EH STORYBOOK), produces a ~1.1 s lush, tight VHS halo without swampiness;
        // at Decay = 0.90+, stretches into deep droning VHS clouds.
        float fbGain = roomMode
            ? (0.32f + 0.46f * fb::clamp(decayNorm))
            : (0.46f + 0.495f * fb::clamp(decayNorm));
        if (freeze) fbGain = 0.9992f;

        const float lpAlpha = freeze
            ? fb::fastOnePoleHz(3600.0f, sr)
            : fb::fastOnePoleHz(std::max(700.0f, std::min(14000.0f, dampHz)), sr);
        const float hpAlpha = fb::fastOnePoleHz(95.0f, sr);

        lp0 += lpAlpha * (h0 - lp0); hp0 += hpAlpha * (lp0 - hp0);
        lp1 += lpAlpha * (h1 - lp1); hp1 += hpAlpha * (lp1 - hp1);
        lp2 += lpAlpha * (h2 - lp2); hp2 += hpAlpha * (lp2 - hp2);
        lp3 += lpAlpha * (h3 - lp3); hp3 += hpAlpha * (lp3 - hp3);

        const float f0 = (lp0 - hp0) * fbGain;
        const float f1 = (lp1 - hp1) * fbGain;
        const float f2 = (lp2 - hp2) * fbGain;
        const float f3 = (lp3 - hp3) * fbGain;

        const float inGain = roomMode ? 0.50f : 0.46f;
        d0[w0] = fb::safe(softClip(f0 + diffL * inGain));
        d1[w1] = fb::safe(softClip(f1 + diffR * inGain));
        d2[w2] = fb::safe(softClip(f2 - diffL * inGain * 0.85f));
        d3[w3] = fb::safe(softClip(f3 + diffR * inGain * 0.85f));

        if (++w0 >= kLen0) w0 = 0;
        if (++w1 >= kLen1) w1 = 0;
        if (++w2 >= kLen2) w2 = 0;
        if (++w3 >= kLen3) w3 = 0;

        prevOutL = currOutL;
        prevOutR = currOutR;
        currOutL = 0.56f * (r0 + r2);
        currOutR = 0.56f * (r1 + r3);
    }

    void process(float inL, float inR, float decayNorm, float playSpeedNorm, float dampHz,
                 bool roomMode, bool freeze, float sr, float& outL, float& outR) {
        // Play Speed maps 0..1 -> 0.25x .. 1.00x (EH STORYBOOK 0.76 -> 0.82x clock / stretched VHS texture)
        const float speed = 0.25f + 0.75f * fb::clamp(playSpeedNorm);
        clockPhase += speed;
        if (clockPhase >= 1.0f) {
            clockPhase -= 1.0f;
            tickTank(inL, inR, decayNorm, dampHz, roomMode, freeze, sr * speed);
        }
        // Blend smooth interpolation with slight ZOH VHS clock aliasing at low Play Speed
        const float zohAmt = fb::clamp((0.88f - speed) * 0.85f);
        const float interpL = prevOutL + (currOutL - prevOutL) * clockPhase;
        const float interpR = prevOutR + (currOutR - prevOutR) * clockPhase;
        outL = fb::mix(interpL, currOutL, zohAmt);
        outR = fb::mix(interpR, currOutR, zohAmt);
    }
};

} // namespace detail

struct Engine {
    // Zero-initialized members keep Engine in .bss (saves ~36 KB Daisy Seed internal Flash!)
    float* tapeBuf  = nullptr;
    float* echoBuf  = nullptr;
    float* pitchBuf = nullptr;
    float sampleRate = 0.0f;

    detail::LadderFilter fltL, fltR;
    detail::VinylDustGen vinylDust;
    detail::SramVarispeedVhsReverb reverb;
    fb::Random noiseRngL{0};
    fb::Random noiseRngR{0};
    fb::Random driftRng{0};

    int tapeWrite  = 0;
    int echoWrite  = 0;
    int pitchWrite = 0;

    // Sample-and-hold / bitcrusher state
    float srPhase = 0.0f;
    float holdL = 0.0f, holdR = 0.0f;

    // Envelope follower, slow playing-level reference, & trails bypass ramp
    float envFollow = 0.0f;
    float signalRef = 0.0f;
    float engageRamp = 0.0f;

    // Hold Modifier: Random Stutter (EH STORYBOOK!) + Tape Brake / Drift Brake
    bool stutterActive = false;
    int stutterStart = 0;
    int stutterLen = 0;
    float stutterPos = 0.0f;
    float stutterRate = 0.0f;
    float stutterBlend = 0.0f;
    float tapeSpeed = 0.0f;
    float stopReadDelay = 0.0f;
    float echoLpL = 0.0f, echoLpR = 0.0f;

    // Post Tape Mod oscillators, random wow wander, flutter noise & tone filters
    float wowPhaseA = 0.0f;
    float wowPhaseB = 0.0f;
    float flutPhase = 0.0f;
    float driftTarget = 0.0f;
    float driftSmooth = 0.0f;
    float driftSlow = 0.0f;
    int driftCounter = 0;
    float tapeLpL = 0.0f, tapeLpR = 0.0f;
    float tapeHpL = 0.0f, tapeHpR = 0.0f;

    // Living pre-filter noise character (gentle slow reel weave + warm pink/white tilt drift)
    float noiseWeavePhase = 0.0f;
    float noiseTiltL = 0.0f, noiseTiltR = 0.0f;
    float noiseAmpDrift = 0.0f, noiseAmpTarget = 0.0f;
    float noiseColorDrift = 0.0f, noiseColorTarget = 0.0f;
    int noiseDriftCnt = 0;

    // Smoothed VHS Delay time (tape-inertia glide when turning Delay Time or VHS Speed!)
    float smDelaySec = 0.0f;

    // Stereo overlapping Hann-windowed pitch shifter
    float pitchPhase = 0.0f;

    // Smoothed controls to eliminate zipper noise
    float smSampleRate = 0.0f;
    float smBitDepth   = 0.0f;
    float smCutoff     = 0.0f;
    float smRes        = 0.0f;
    float smWarble     = 0.0f;
    float smFlutter    = 0.0f;
    float smMix        = 0.0f;
    float smLevel      = 0.0f;
    float smVhsMix     = 0.0f;
    float smVhsSpeed   = 0.0f;
    float smMicroTune  = 0.0f;
    float smPreGain    = 0.0f;
    float smNoise      = 0.0f;
    float smDust       = 0.0f;
    float smWidth      = 0.0f;

    // Status readback for demo HUD
    bool holdModActive = false;
    float activeCutoffHz = 0.0f;
    float activeRateHz   = 0.0f;
    int sbCtrlTick = 0;
    float cachedLadA = 0.1f, cachedLadK = 0.0f, cachedLadInvDen = 1.0f, cachedLadBass = 1.0f, cachedOutGain = 1.0f;

    void init(float* arena, size_t totalFloats, float sr = 48000.0f) {
        sampleRate = (sr > 8000.0f && sr < 192000.0f) ? sr : 48000.0f;
        if (arena && totalFloats >= kTotalFloats) {
            std::memset(arena, 0, kTotalFloats * sizeof(float));
            tapeBuf  = arena;
            echoBuf  = tapeBuf + kTapeFrames * 2;
            pitchBuf = echoBuf + kEchoFrames * 2;
        } else {
            tapeBuf = echoBuf = pitchBuf = nullptr;
        }
        reset();
    }

    void reset() {
        if (sampleRate <= 0.0f) sampleRate = 48000.0f;
        if (tapeBuf)  std::memset(tapeBuf,  0, kTapeFrames  * 2 * sizeof(float));
        if (echoBuf)  std::memset(echoBuf,  0, kEchoFrames  * 2 * sizeof(float));
        if (pitchBuf) std::memset(pitchBuf, 0, kPitchFrames * 2 * sizeof(float));
        fltL.reset();
        fltR.reset();
        vinylDust.reset();
        reverb.reset();
        noiseRngL.state = 0x53545242u;
        noiseRngR.state = 0x9e3779b9u;
        driftRng.state  = 0x2468ace1u;
        tapeWrite = echoWrite = pitchWrite = 0;
        srPhase = 0.0f;
        holdL = holdR = 0.0f;
        envFollow = 0.0f;
        signalRef = 0.03f;
        engageRamp = 1.0f;
        stutterActive = false;
        stutterStart = 0;
        stutterLen = 7200;
        stutterPos = 0.0f;
        stutterRate = 1.0f;
        stutterBlend = 0.0f;
        tapeSpeed = 1.0f;
        stopReadDelay = 1.0f;
        echoLpL = echoLpR = 0.0f;
        wowPhaseA = 0.0f;
        wowPhaseB = 0.37f;
        flutPhase = 0.19f;
        driftTarget = driftSmooth = driftSlow = 0.0f;
        driftCounter = 0;
        tapeLpL = tapeLpR = 0.0f;
        tapeHpL = tapeHpR = 0.0f;
        noiseWeavePhase = 0.0f;
        noiseTiltL = noiseTiltR = 0.0f;
        noiseAmpDrift = noiseAmpTarget = 0.88f;
        noiseColorDrift = noiseColorTarget = 0.50f;
        noiseDriftCnt = 0;
        smDelaySec = 0.34f;
        pitchPhase = 0.0f;
        // Initialize smoothers to exact EH STORYBOOK defaults
        smSampleRate = 0.00f;
        smBitDepth   = 0.31f;
        smCutoff     = 0.39f;
        smRes        = 0.43f;
        smWarble     = 0.19f;
        smFlutter    = 0.07f;
        smMix        = 1.00f;
        smLevel      = 0.55f;
        smVhsMix     = 0.29f;
        smVhsSpeed   = 0.76f;
        smMicroTune  = 0.00f;
        smPreGain    = 0.13f;
        smNoise      = 0.00f;
        smDust       = 0.00f;
        smWidth      = 0.22f;
        holdModActive = false;
        activeCutoffHz = 1350.0f;
        activeRateHz   = 48000.0f;
    }

    void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        if (!tapeBuf || !echoBuf || !pitchBuf) {
            outL = fb::safe(inL);
            outR = fb::safe(inR);
            return;
        }

        const float sr = sampleRate;
        const float smooth = fb::fastOnePoleHz(35.0f, sr);

        smSampleRate += smooth * (fb::clamp(p.sampleRate)  - smSampleRate);
        smBitDepth   += smooth * (fb::clamp(p.bitDepth)    - smBitDepth);
        smCutoff     += smooth * (fb::clamp(p.filterCut)   - smCutoff);
        smRes        += smooth * (fb::clamp(p.resonance)   - smRes);
        smWarble     += smooth * (fb::clamp(p.warble)      - smWarble);
        smFlutter    += smooth * (fb::clamp(p.flutter)     - smFlutter);
        smMix        += smooth * (fb::clamp(p.mix)         - smMix);
        smLevel      += smooth * (fb::clamp(p.level)       - smLevel);
        smVhsMix     += smooth * (fb::clamp(p.vhsMix)      - smVhsMix);
        smVhsSpeed   += smooth * (fb::clamp(p.vhsSpeed)    - smVhsSpeed);
        smMicroTune  += smooth * (fb::clamp(p.microTune)   - smMicroTune);
        smPreGain    += smooth * (fb::clamp(p.preampGain)  - smPreGain);
        smNoise      += smooth * (fb::clamp(p.noiseFloor)  - smNoise);
        smDust       += smooth * (fb::clamp(p.dustLevel)   - smDust);
        smWidth      += smooth * (fb::clamp(p.stereoWidth) - smWidth);

        // Smooth trails-enabled bypass gate
        const float engTarget = p.engaged ? 1.0f : 0.0f;
        engageRamp += (engTarget - engageRamp) * fb::fastOnePoleSec(0.012f, sr);
        if (std::fabs(engageRamp - engTarget) < 1e-4f) engageRamp = engTarget;

        // Input envelope follower & slow playing-level reference
        const float peak = std::max(std::fabs(inL), std::fabs(inR));
        const float envCoef = (peak > envFollow)
            ? fb::fastOnePoleSec(0.004f, sr)
            : fb::fastOnePoleSec(0.090f, sr);
        envFollow += envCoef * (peak - envFollow);

        // Tracks actual playing level so both quiet DI guitar (-39 dBFS) and hot harp/keys (-14 dBFS)
        // get the exact same musical noise-to-signal ratio (~-24 dB below peaks at Noise = 38%)!
        const float refTarget = std::max(0.012f, std::min(0.45f, envFollow * 1.45f));
        const float refCoef = (refTarget > signalRef)
            ? fb::fastOnePoleSec(0.060f, sr)
            : fb::fastOnePoleSec(5.500f, sr);
        signalRef += refCoef * (refTarget - signalRef);

        float sigL = inL * engageRamp;
        float sigR = inR * engageRamp;

        // ====================================================================
        // STAGE 1 (PRE): VINYL / TUBE / CLEAN PREAMP
        // Exact EH STORYBOOK: Vinyl (77), Gain 13%, Dust Level 21%, Dust Amt Heavy (86)
        // ====================================================================
        float dustAirL = 0.0f, dustAirR = 0.0f;
        if (p.preampMode == 0) {
            // Tube Preamp: warm midrange saturation (level-compensated)
            const float gain = 1.0f + smPreGain * 4.2f;
            const float comp = 1.0f / (1.0f + 0.36f * (gain - 1.0f));
            sigL = detail::softClip(sigL * gain) * comp;
            sigR = detail::softClip(sigR * gain) * comp;
        } else if (p.preampMode == 2) {
            // Vinyl Preamp: gentle phonograph warmth + dual-layer spinning-record vinyl dust
            float dPreL = 0.0f, dPreR = 0.0f;
            if (engageRamp > 0.001f && smDust > 0.005f) {
                vinylDust.process(smDust, p.dustAmt, sr, dPreL, dPreR, dustAirL, dustAirR);
                const float dScale = signalRef * 2.10f * engageRamp;
                dPreL    *= dScale;
                dPreR    *= dScale;
                dustAirL *= dScale;
                dustAirR *= dScale;
            }
            const float gain = 1.0f + smPreGain * 2.4f;
            const float comp = 1.0f / (1.0f + 0.25f * (gain - 1.0f));
            sigL = detail::softClip((sigL + dPreL) * gain) * comp;
            sigR = detail::softClip((sigR + dPreR) * gain) * comp;
        }

        // ====================================================================
        // STAGE 2 (PRE): BIT & SAMPLE-RATE CRUSHER (BIT SCALING ON)
        // Exact EH STORYBOOK: Sample Rate = 48 kHz (0% crush), Bits = 69% (31% crush)
        // ====================================================================
        const float rateHz = detail::mapExp(1.0f - smSampleRate, 1500.0f, sr);
        activeRateHz = rateHz;
        const float srStep = std::max(0.01f, std::min(1.0f, rateHz / sr));

        // 0.0 = 24-bit clean, 0.31 (EH Storybook) = ~15-bit subtle digital sheen, 1.0 = 4-bit crunch
        const float bits = 24.0f - smBitDepth * 20.0f;
        const float bitSteps = fb::fastPow2(std::max(3.0f, bits - 1.0f));

        if (smSampleRate > 0.01f || smBitDepth > 0.02f) {
            srPhase += srStep;
            if (srPhase >= 1.0f) {
                srPhase -= std::floor(srPhase);
                if (smBitDepth > 0.02f) {
                    // Normalize gently around playing level for Ottobit X's Bit Scaling behavior
                    const float normRef = std::max(0.08f, signalRef * 2.2f);
                    holdL = (std::round((sigL / normRef) * bitSteps) / bitSteps) * normRef;
                    holdR = (std::round((sigR / normRef) * bitSteps) / bitSteps) * normRef;
                } else {
                    holdL = sigL;
                    holdR = sigR;
                }
            }
            // When Sample Rate is 0 (clean 48 kHz) and Bits is moderate, keep full clarity
            const float crushBlend = fb::clamp(std::max(smSampleRate * 6.0f, smBitDepth * 2.5f));
            sigL = fb::mix(sigL, holdL, crushBlend);
            sigR = fb::mix(sigR, holdR, crushBlend);
        } else {
            holdL = sigL;
            holdR = sigR;
        }

        // ====================================================================
        // STAGE 3 (PRE): GLITCH — HOLD MODIFIER RANDOM STUTTER / TAPE BRAKE
        // Exact EH STORYBOOK: Stutter (37), triggered by Hold Modifier footswitch!
        // ====================================================================
        const bool wantStutter = p.holdActive && (p.holdMode == 0);
        if (wantStutter && !stutterActive) {
            stutterActive = true;
            // Random musical stutter slice (70 ms .. 240 ms) + random speed (0.5x, 1x, -1x, 2x)
            const float rLen = driftRng.next();
            stutterLen = int(sr * (0.070f + rLen * 0.170f));
            stutterLen = std::max(1024, std::min(int(kEchoFrames / 3), stutterLen));
            stutterStart = (echoWrite - stutterLen + int(kEchoFrames)) % int(kEchoFrames);
            stutterPos = 0.0f;
            const float rSpd = driftRng.next();
            stutterRate = (rSpd < 0.25f) ? 0.5f : (rSpd < 0.65f ? 1.0f : (rSpd < 0.85f ? -1.0f : 2.0f));
        } else if (!wantStutter) {
            stutterActive = false;
        }

        const float brakeRate = 1.0f / (0.35f * sr);
        const bool wantBrake = p.holdActive && (p.holdMode != 0);
        const float minSpeed = (p.holdMode == 2) ? 0.50f : 0.0f;
        if (wantBrake) tapeSpeed = std::max(minSpeed, tapeSpeed - brakeRate);
        else           tapeSpeed = std::min(1.0f, tapeSpeed + brakeRate * 1.9f);
        const bool brakeActive = (tapeSpeed < 0.995f);

        // Record into echoBuf whenever not stuttering/braking (also serves VHS Delay mode!)
        // Base VHS Delay time comes from Tap Tempo (Center · Shape Left footswitch) or Delay Time knob (60..900 ms),
        // then stretched smoothly by VHS Play Speed (lowering Play Speed elongates & pitch-glides the repeats!).
        const float rawDelaySec = p.hasTapTempo
            ? std::max(0.06f, std::min(0.90f, p.tapSeconds))
            : detail::mapExp(fb::clamp(p.delayTime), 0.06f, 0.85f);
        const float speedRatio = 0.35f + 0.65f * smVhsSpeed;
        const float targetDelaySec = std::min(0.95f, rawDelaySec / speedRatio);
        // Tape-inertia glide when changing Delay Time or VHS Speed
        smDelaySec += (targetDelaySec - smDelaySec) * fb::fastOnePoleSec(0.045f, sr);

        float echoTapL = 0.0f, echoTapR = 0.0f;
        const float echoDampA = fb::fastOnePoleHz(1600.0f + smVhsSpeed * 3800.0f, sr);
        float echoInL = sigL, echoInR = sigR;
        if (p.ambMode == 2 && !stutterActive && !brakeActive) {
            // Stereo 3:4 dotted-eighth feel (L = 75% of delay time, R = 100% of delay time)
            const float dR = std::max(64.0f, std::min(float(kEchoFrames - 64), smDelaySec * sr));
            const float dL = std::max(48.0f, dR * 0.75f);
            float tmp = 0.0f;
            detail::readCubicStereo(echoBuf, int(kEchoFrames), float(echoWrite) - dL, echoTapL, tmp);
            detail::readCubicStereo(echoBuf, int(kEchoFrames), float(echoWrite) - dR, tmp, echoTapR);
            echoLpL += echoDampA * (echoTapL - echoLpL);
            echoLpR += echoDampA * (echoTapR - echoLpR);
            const float echoFb = p.freeze ? 0.96f : (0.16f + fb::clamp(p.vhsDecay) * 0.68f);
            echoInL = detail::softClip(sigL + (echoLpL * 0.72f + echoLpR * 0.28f) * echoFb);
            echoInR = detail::softClip(sigR + (echoLpR * 0.72f + echoLpL * 0.28f) * echoFb);
        }
        if (!stutterActive) {
            echoBuf[echoWrite * 2]     = fb::safe(echoInL);
            echoBuf[echoWrite * 2 + 1] = fb::safe(echoInR);
        }

        // Smooth stutter crossfade
        const float stTarget = stutterActive ? 1.0f : 0.0f;
        stutterBlend += (stTarget - stutterBlend) * fb::fastOnePoleSec(0.008f, sr);
        if (stutterBlend > 0.001f) {
            stutterPos += stutterRate;
            if (stutterPos >= float(stutterLen)) {
                stutterPos -= float(stutterLen);
                // Re-randomize slice length slightly on loop boundaries for organic Ottobit random stutter
                if (stutterActive && driftRng.next() < 0.35f) {
                    const float rSpd = driftRng.next();
                    stutterRate = (rSpd < 0.30f) ? 0.5f : (rSpd < 0.75f ? 1.0f : -1.0f);
                }
            } else if (stutterPos < 0.0f) {
                stutterPos += float(stutterLen);
            }
            const float normP = stutterPos / float(stutterLen);
            // Smooth edge fade (10% edges) so stutter loops never click
            float win = 1.0f;
            if (normP < 0.08f)      win = normP / 0.08f;
            else if (normP > 0.92f) win = (1.0f - normP) / 0.08f;
            float stL = 0.0f, stR = 0.0f;
            detail::readLinearStereo(echoBuf, int(kEchoFrames), float(stutterStart) + stutterPos, stL, stR);
            sigL = fb::mix(sigL, stL * win, stutterBlend);
            sigR = fb::mix(sigR, stR * win, stutterBlend);
        } else if (brakeActive) {
            stopReadDelay += (1.0f - tapeSpeed);
            if (p.holdMode == 2 && stopReadDelay > float(kEchoFrames - 512)) {
                stopReadDelay -= float(kEchoFrames / 2);
            }
            stopReadDelay = std::max(1.0f, std::min(float(kEchoFrames - 16), stopReadDelay));
            float brkL = 0.0f, brkR = 0.0f;
            detail::readLinearStereo(echoBuf, int(kEchoFrames), float(echoWrite) - stopReadDelay, brkL, brkR);
            const float stopGain = (p.holdMode == 2) ? 1.0f : std::min(1.0f, tapeSpeed * 2.2f);
            sigL = brkL * stopGain;
            sigR = brkR * stopGain;
        } else {
            stopReadDelay = 1.0f;
        }
        if (!stutterActive) {
            if (++echoWrite >= int(kEchoFrames)) echoWrite = 0;
        }
        holdModActive = stutterActive || brakeActive;

        // ====================================================================
        // STAGE 4 (AMBIENCE — MIDDLE, BEFORE TAPE MOD & FILTER!):
        // Variable Play-Speed VHS REVERB (EH = VHS Verb, Decay 24%, Play Speed 76%, Mix 29%)
        // ====================================================================
        float verbL = 0.0f, verbR = 0.0f;
        const bool roomMode = (p.ambMode == 1);
        const float verbDampHz = 2800.0f + smVhsSpeed * 5200.0f;
        reverb.process(sigL, sigR, fb::clamp(p.vhsDecay), smVhsSpeed, verbDampHz, roomMode, p.freeze, sr, verbL, verbR);

        if (p.ambMode == 2) {
            // VHS Delay + light reverb halo
            sigL = sigL * (1.0f - smVhsMix * 0.22f) + echoLpL * smVhsMix * 0.85f + verbL * smVhsMix * 0.35f;
            sigR = sigR * (1.0f - smVhsMix * 0.22f) + echoLpR * smVhsMix * 0.85f + verbR * smVhsMix * 0.35f;
        } else {
            // VHS Reverb / Tape Room: blends slowed-down VHS trails right into the tape & filter chain!
            sigL = sigL * (1.0f - smVhsMix * 0.24f) + verbL * smVhsMix * 1.15f;
            sigR = sigR * (1.0f - smVhsMix * 0.24f) + verbR * smVhsMix * 1.15f;
        }

        // ====================================================================
        // STAGE 5 (POST — AFTER VHS REVERB!): MERIS TAPE MOD + LO-FI PITCH
        // Exact EH STORYBOOK: Wow 19%, Flutter 7%, Highs 50%, Lows 38%, Mix 100%
        // ====================================================================
        wowPhaseA += 0.44f / sr;
        wowPhaseB += 0.71f / sr;
        flutPhase += 5.40f / sr;
        if (wowPhaseA >= 1.0f) wowPhaseA -= 1.0f;
        if (wowPhaseB >= 1.0f) wowPhaseB -= 1.0f;
        if (flutPhase >= 1.0f) flutPhase -= 1.0f;

        if (--driftCounter <= 0) {
            driftCounter = int(sr * (0.20f + 0.50f * driftRng.next()));
            driftTarget = driftRng.next() * 2.0f - 1.0f;
        }
        const float dA1 = fb::fastOnePoleHz(1.3f, sr);
        const float dA2 = fb::fastOnePoleHz(0.8f, sr);
        driftSmooth += dA1 * (driftTarget - driftSmooth);
        driftSlow   += dA2 * (driftSmooth - driftSlow);

        // Cohesive Post Tape Mod: bends notes + VHS reverb tails together as one tape recording!
        // Calibrated so Wow = 0.19 (EH Storybook) gives gentle, dreamy pitch sag (~±14 cents),
        // and Wow = 0.80 gives deep melted-cassette wobble!
        const float wowWave  = 0.58f * fb::fastSinTurn(wowPhaseA)
                             + 0.42f * fb::fastSinTurn(wowPhaseB);
        const float flutWave = fb::fastSinTurn(flutPhase) * (0.70f + 0.30f * driftSmooth);

        const float baseModMs = (wowWave * 11.5f + driftSlow * 7.5f) * smWarble
                              + (flutWave * 3.2f) * smFlutter;
        const float stereoModMs = fb::fastCosTurn(wowPhaseB) * 1.4f * smWarble * smWidth;

        const float dlySampsL = std::max(8.0f, std::min(float(kTapeFrames - 12),
            (22.0f + baseModMs + stereoModMs) * (sr / 1000.0f)));
        const float dlySampsR = std::max(8.0f, std::min(float(kTapeFrames - 12),
            (22.0f + baseModMs - stereoModMs + smMicroTune * 3.5f) * (sr / 1000.0f)));

        tapeBuf[tapeWrite * 2]     = fb::safe(sigL);
        tapeBuf[tapeWrite * 2 + 1] = fb::safe(sigR);

        float warbL = 0.0f, warbR = 0.0f;
        float tDummy = 0.0f;
        detail::readCubicStereo(tapeBuf, int(kTapeFrames), float(tapeWrite) - dlySampsL, warbL, tDummy);
        detail::readCubicStereo(tapeBuf, int(kTapeFrames), float(tapeWrite) - dlySampsR, tDummy, warbR);
        if (++tapeWrite >= int(kTapeFrames)) tapeWrite = 0;

        // Tape Mod Highs/Lows vintage rolloff (Tape Tone = 0.46 matches EH Highs 50% / Lows 38%)
        const float tLpHz = detail::mapExp(fb::clamp(p.tapeTone), 2200.0f, 16000.0f);
        const float tHpHz = detail::mapExp(1.0f - fb::clamp(p.tapeTone), 35.0f, 160.0f);
        const float tLpA = fb::fastOnePoleHz(tLpHz, sr);
        const float tHpA = fb::fastOnePoleHz(tHpHz, sr);
        tapeLpL += tLpA * (warbL - tapeLpL);
        tapeLpR += tLpA * (warbR - tapeLpR);
        tapeHpL += tHpA * (tapeLpL - tapeHpL);
        tapeHpR += tHpA * (tapeLpR - tapeHpR);
        // Subtle flutter amplitude shimmer on the tape head
        const float flutAm = 1.0f - smFlutter * 0.16f * (0.5f + 0.5f * flutWave);
        sigL = (tapeLpL - tapeHpL * 0.45f) * flutAm;
        sigR = (tapeLpR - tapeHpR * 0.45f) * flutAm;

        // Post LO-FI Pitch / ±1 Octave Shimmer (bypassed cleanly when Mode = Lo-Fi & Micro-Tune = 0)
        pitchBuf[pitchWrite * 2]     = fb::safe(sigL);
        pitchBuf[pitchWrite * 2 + 1] = fb::safe(sigR);
        if (p.pitchMode != 1 || smMicroTune > 0.02f) {
            const float ratio = (p.pitchMode == 0) ? 2.0f
                              : (p.pitchMode == 2 ? 0.5f : (1.004f + smMicroTune * 0.005f));
            const float winSamps = 1536.0f * (sr / 48000.0f);
            pitchPhase += (1.0f - ratio) / winSamps;
            pitchPhase = fb::wrap(pitchPhase, 1.0f);
            const float phA = pitchPhase;
            const float phB = (phA >= 0.5f) ? (phA - 0.5f) : (phA + 0.5f);
            const float wA  = 4.0f * phA * (1.0f - phA);
            const float wB  = 4.0f * phB * (1.0f - phB);
            const float wNorm = 1.0f / std::max(0.001f, wA + wB);
            float pAL = 0.0f, pAR = 0.0f, pBL = 0.0f, pBR = 0.0f;
            detail::readLinearStereo(pitchBuf, int(kPitchFrames), float(pitchWrite) - (16.0f + phA * winSamps), pAL, pAR);
            detail::readLinearStereo(pitchBuf, int(kPitchFrames), float(pitchWrite) - (16.0f + phB * winSamps), pBL, pBR);
            const float shiftL = (pAL * wA + pBL * wB) * wNorm;
            const float shiftR = (pAR * wA + pBR * wB) * wNorm;
            const float pBlend = (p.pitchMode == 1) ? (smMicroTune * 0.45f) : (0.20f + smMicroTune * 0.55f);
            sigL = sigL * (1.0f - pBlend * 0.40f) + shiftL * pBlend;
            sigR = sigR * (1.0f - pBlend * 0.40f) + shiftR * pBlend;
        }
        if (++pitchWrite >= int(kPitchFrames)) pitchWrite = 0;

        // ====================================================================
        // STAGE 6 (POST — LAST BEFORE MIX!): 24 dB RESONANT LADDER + NOISE [FILTER]
        // Exact EH STORYBOOK:
        //   Frequency = 39.4% (50/127 -> ~1.05 kHz)
        //   Resonance = 43.3% (55/127)
        //   Noise     = 37.8% (48/127): subtle, living tape-oxide noise breathing through the 24 dB Ladder
        // ====================================================================
        float nL = 0.0f, nR = 0.0f;
        if (smNoise > 0.005f && engageRamp > 0.001f) {
            const float wL = noiseRngL.next() * 2.0f - 1.0f;
            const float wR = noiseRngR.next() * 2.0f - 1.0f;

            // Living reel weave (0.37 Hz) + irregular slow oxide density & color wander
            noiseWeavePhase += 0.37f / sr;
            if (noiseWeavePhase >= 1.0f) noiseWeavePhase -= 1.0f;
            if (--noiseDriftCnt <= 0) {
                noiseDriftCnt    = int(sr * (0.20f + 0.55f * noiseRngL.next()));
                noiseAmpTarget   = 0.62f + 0.56f * noiseRngR.next();
                noiseColorTarget = 0.18f + 0.72f * noiseRngL.next();
            }
            const float ndA = fb::fastOnePoleHz(1.1f, sr);
            noiseAmpDrift   += ndA * (noiseAmpTarget   - noiseAmpDrift);
            noiseColorDrift += ndA * (noiseColorTarget - noiseColorDrift);

            // Subtle drifting warm tilt (moves gently between velvety pink oxide & airy tape hiss)
            const float tiltA = fb::fastOnePoleHz(800.0f + noiseColorDrift * 2800.0f, sr);
            noiseTiltL += tiltA * (wL - noiseTiltL);
            noiseTiltR += tiltA * (wR - noiseTiltR);
            const float texL = fb::mix(noiseTiltL * 1.45f, wL * 0.70f, 0.20f + noiseColorDrift * 0.38f);
            const float texR = fb::mix(noiseTiltR * 1.45f, wR * 0.70f, 0.20f + noiseColorDrift * 0.38f);

            // Correlated tape bed with gentle slow stereo breathing
            const float weave = 0.72f + 0.28f * fb::fastSinTurn(noiseWeavePhase);
            const float panMod = 0.20f * fb::fastCosTurn(noiseWeavePhase);
            const float rawNL = texL * (0.76f + panMod) + texR * (0.24f - panMod);
            const float rawNR = texR * (0.76f - panMod) + texL * (0.24f + panMod);

            // Restrained, soft-ceiling taper so Noise stays subtle at 38% and never overpowers even at 100%
            const float noiseTaper = smNoise / (0.65f + 0.65f * smNoise);
            const float agcDuck = 1.0f / (1.0f + std::min(1.4f, (envFollow / std::max(0.012f, signalRef)) * 0.50f));
            const float nScale = noiseTaper * signalRef * 0.18f * weave * noiseAmpDrift
                               * (0.76f + 0.36f * agcDuck) * (0.90f + 0.10f * flutWave) * engageRamp;
            nL = rawNL * nScale;
            nR = rawNR * nScale;
        }

        // Compute shared stereo ladder coefficients + output gain at control rate (every 16 samples)
        if ((sbCtrlTick++ & 15) == 0) {
            float baseCutHz = detail::mapExp(smCutoff, 140.0f, 16000.0f);
            const float envScale = 1.85f;
            if (p.envMode == 0) {
                baseCutHz *= fb::fastPow2(std::min(2.6f, envFollow * 2.4f * envScale));
            } else if (p.envMode == 2) {
                baseCutHz *= fb::fastPow2(-std::min(2.2f, envFollow * 2.0f * envScale));
            }
            const float cutoffHz = std::max(140.0f, std::min(16000.0f, baseCutHz));
            activeCutoffHz = cutoffHz;
            const float fc = std::max(80.0f, std::min(sr * 0.42f, cutoffHz));
            const float g = fb::fastTanPi(fc / sr);
            cachedLadA = g / (1.0f + g);
            const float r = fb::clamp(smRes * 0.85f, 0.0f, 0.85f);
            cachedLadK = r * 3.55f;
            const float G = cachedLadA * cachedLadA * cachedLadA * cachedLadA;
            cachedLadInvDen = 1.0f / (1.0f + cachedLadK * G);
            cachedLadBass = 1.0f + 0.42f * r;
            cachedOutGain = (smLevel <= 0.5f)
                ? fb::fastPow2((smLevel - 0.5f) * 2.0f)
                : fb::fastPow2((smLevel - 0.5f) * 3.0f);
        }

        sigL = fltL.process(sigL + nL, cachedLadA, cachedLadK, cachedLadInvDen, cachedLadBass);
        sigR = fltR.process(sigR + nR, cachedLadA, cachedLadK, cachedLadInvDen, cachedLadBass);

        // ====================================================================
        // STAGE 7: POST-FILTER SURFACE DUST, STEREO WIDTH, MAKEUP & MASTER MIX
        // ====================================================================
        // Automatic dark-filter makeup gain so warm ~1.05 kHz Storybook presets stay loud & full!
        const float darkMakeup = 1.62f + (1.0f - smCutoff) * 1.18f;
        float wetL = sigL * darkMakeup + dustAirL;
        float wetR = sigR * darkMakeup + dustAirR;

        const float mid  = 0.5f * (wetL + wetR);
        const float side = 0.5f * (wetL - wetR) * (smWidth * 1.85f);
        wetL = mid + side;
        wetR = mid - side;

        // Level knob: -6 dB at 0%, full unity+ at 50%, +9 dB boost at 100%
        const float outGain = cachedOutGain;
        const float effMix  = smMix * engageRamp;
        const float dryGain = p.engaged ? (1.0f - effMix) : 1.0f;
        const float wetGain = p.engaged ? effMix : smMix;

        const float rawOutL = (inL * dryGain + wetL * wetGain) * (p.engaged ? outGain : 1.0f);
        const float rawOutR = (inR * dryGain + wetR * wetGain) * (p.engaged ? outGain : 1.0f);
        outL = fb::safe(detail::softClip(rawOutL));
        outR = fb::safe(detail::softClip(rawOutR));
    }
};

} // namespace hhstorybook
