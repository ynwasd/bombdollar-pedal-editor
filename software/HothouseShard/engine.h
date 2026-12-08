#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include "../shared/dsp.h"
#include "../shared/fracture-svf.h"

namespace hhshard {

// SDRAM layout (all large stereo buffers live in external SDRAM):
// - 4.0s stereo lookback ring buffer (192,000 * 2 = 384,000 floats)
// - 1.5s stereo locked slice buffer  ( 72,000 * 2 = 144,000 floats)
// - Voice 0 stereo snapshot buffer   ( 72,000 * 2 = 144,000 floats)
// - Voice 1 stereo snapshot buffer   ( 72,000 * 2 = 144,000 floats)
// - 1.5s stereo delay line           ( 72,000 * 2 = 144,000 floats)
// Total: 960,000 floats (~3.84 MB in SDRAM).
static constexpr size_t kLookbackFrames = 192000; // 4.0 s @ 48 kHz
static constexpr size_t kSliceMaxFrames = 72000;  // 1.5 s @ 48 kHz
static constexpr size_t kDelayMaxFrames = 72000;  // 1.5 s @ 48 kHz
static constexpr size_t kTotalFloats =
    (kLookbackFrames + kSliceMaxFrames * 3 + kDelayMaxFrames) * 2;

struct Params {
    // Page 0: One-Shot Engine
    float sliceLength = 0.35f; // 15 ms .. 1.5 s
    float patternRate = 0.48f; // step speed / subdivision
    float burstLength = 0.45f; // 2 .. 16 steps
    float pitchCurve  = 0.65f; // 0..1 (0.5 = flat, <0.5 down, >0.5 climb)
    float glitch      = 0.38f; // spray, reverse, stutter probability
    float mix         = 0.72f; // 0..1 wet/dry blend

    // Page 1: Space & Grit
    float delayTime   = 0.38f; // delay time / subdivision
    float feedback    = 0.48f; // feedback / self-oscillation
    float halo        = 0.46f; // SRAM diffusion reverb
    float filterCut   = 0.50f; // center-detented DJ LP-HP / BP / Comb pitch
    float resGrit     = 0.35f; // resonance + warm grit saturation
    float spread      = 0.62f; // stereo spread / ping-pong offset

    // Page 2: Eurorack CV Matrix
    float modRate     = 0.32f; // LFO or stepped clock rate
    float cvPitch     = 0.50f; // bipolar (-1..+1, 0.5 = 0) -> Pitch & Slice Start
    float cvFilter    = 0.50f; // bipolar -> Filter & Stereo Pan
    float cvGlitch    = 0.50f; // bipolar -> Glitch & Ratchet Speed
    float envFollow   = 0.50f; // bipolar: <0.45 duck, >0.55 auto-trigger & slam
    float crossMod    = 0.15f; // burst audio -> Mod Rate & grain pitch

    // 6 three-way toggles (2 per page)
    int patternMode   = 0; // 0 = Accel, 1 = Groove, 2 = Scatter
    int captureMode   = 0; // 0 = Pre, 1 = Live, 2 = Lock
    int filterType    = 0; // 0 = DJ LP-HP, 1 = Bandpass, 2 = Comb
    int routeMode     = 0; // 0 = Post, 1 = Loop, 2 = Split
    int modSource     = 0; // 0 = LFO, 1 = Stepped Rand, 2 = Burst Env
    int quantizeMode  = 0; // 0 = Free, 1 = Oct-5th, 2 = Pentatonic

    // Performance / runtime state
    bool engaged      = true;
    bool triggerPulse = false;
    bool holdLoop     = false;
    bool freeze       = false;
    bool hasTapTempo  = false;
    float tapSeconds  = 0.5f; // default 120 BPM
};

namespace detail {

inline float softClip(float x) {
    return std::tanh(x);
}

inline int wrapIndex(int idx, int len) {
    if (len <= 0) return 0;
    int r = idx % len;
    if (r < 0) r += len;
    return r;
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
    const float l0 = buf[i0 * 2],     r0 = buf[i0 * 2 + 1];
    const float l1 = buf[i1 * 2],     r1 = buf[i1 * 2 + 1];
    outL = l0 + (l1 - l0) * frac;
    outR = r0 + (r1 - r0) * frac;
}

inline float semitonesToRatio(float st) {
    return std::pow(2.0f, st / 12.0f);
}

inline float quantizePitchRatio(float semitones, int quantizeMode) {
    semitones = std::max(-18.0f, std::min(24.0f, semitones));
    if (quantizeMode == 0) {
        return semitonesToRatio(semitones);
    }
    static constexpr float kOctFifth[] = {
        -12.0f, -5.0f, 0.0f, 7.0f, 12.0f, 19.0f, 24.0f
    };
    static constexpr float kPentatonic[] = {
        -12.0f, -9.0f, -7.0f, -5.0f, -2.0f, 0.0f,
        3.0f, 5.0f, 7.0f, 10.0f, 12.0f, 15.0f, 19.0f, 24.0f
    };
    const float* table = (quantizeMode == 1) ? kOctFifth : kPentatonic;
    const int count = (quantizeMode == 1) ? 7 : 14;
    float best = table[0];
    float bestDist = std::fabs(semitones - best);
    for (int i = 1; i < count; ++i) {
        const float d = std::fabs(semitones - table[i]);
        if (d < bestDist) {
            bestDist = d;
            best = table[i];
        }
    }
    return semitonesToRatio(best);
}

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

// Compact, lush 4-line Hadamard FDN + 4-stage allpass diffusion Halo Reverb
// Lives entirely in fast internal SRAM/DTCMRAM (~15 KB) so it never bottlenecks SDRAM.
struct SramHaloReverb {
    Allpass<149> apL1;
    Allpass<211> apL2;
    Allpass<173> apR1;
    Allpass<241> apR2;

    static constexpr int kLen0 = 701;
    static constexpr int kLen1 = 827;
    static constexpr int kLen2 = 953;
    static constexpr int kLen3 = 1103;
    float d0[kLen0]{}, d1[kLen1]{}, d2[kLen2]{}, d3[kLen3]{};
    int w0 = 0, w1 = 0, w2 = 0, w3 = 0;
    float lp0 = 0.0f, lp1 = 0.0f, lp2 = 0.0f, lp3 = 0.0f;
    float lfoPhase = 0.0f;

    void reset() {
        apL1.reset(); apL2.reset(); apR1.reset(); apR2.reset();
        for (int i = 0; i < kLen0; ++i) d0[i] = 0.0f;
        for (int i = 0; i < kLen1; ++i) d1[i] = 0.0f;
        for (int i = 0; i < kLen2; ++i) d2[i] = 0.0f;
        for (int i = 0; i < kLen3; ++i) d3[i] = 0.0f;
        w0 = w1 = w2 = w3 = 0;
        lp0 = lp1 = lp2 = lp3 = 0.0f;
        lfoPhase = 0.0f;
    }

    void process(float inL, float inR, float amount, bool freeze, float sr, float& outL, float& outR) {
        lfoPhase += 0.37f / sr;
        if (lfoPhase >= 1.0f) lfoPhase -= 1.0f;
        const float mod = std::sin(6.2831853f * lfoPhase) * 2.8f;

        const float feed = freeze ? 0.0f : 1.0f;
        const float diffL = apL2.process(apL1.process(inL * feed, 0.56f), 0.52f);
        const float diffR = apR2.process(apR1.process(inR * feed, 0.54f), 0.50f);

        const float r0 = readLinearMono(d0, kLen0, float(w0) - float(kLen0 - 6) + mod);
        const float r1 = readLinearMono(d1, kLen1, float(w1) - float(kLen1 - 6) - mod * 0.8f);
        const float r2 = readLinearMono(d2, kLen2, float(w2) - float(kLen2 - 6) + mod * 0.6f);
        const float r3 = readLinearMono(d3, kLen3, float(w3) - float(kLen3 - 6) - mod * 0.9f);

        // 4x4 orthogonal Hadamard mixing
        const float h0 = 0.5f * ( r0 + r1 + r2 + r3);
        const float h1 = 0.5f * ( r0 - r1 + r2 - r3);
        const float h2 = 0.5f * ( r0 + r1 - r2 - r3);
        const float h3 = 0.5f * ( r0 - r1 - r2 + r3);

        const float decay = freeze ? 0.999f : (0.58f + 0.35f * amount);
        const float damp  = freeze ? 0.08f  : (0.28f - 0.12f * amount);

        lp0 += (h0 - lp0) * (1.0f - damp);
        lp1 += (h1 - lp1) * (1.0f - damp);
        lp2 += (h2 - lp2) * (1.0f - damp);
        lp3 += (h3 - lp3) * (1.0f - damp);

        d0[w0] = fb::safe(softClip((lp0 * decay + diffL * 0.45f) * 1.05f) * 0.95f);
        d1[w1] = fb::safe(softClip((lp1 * decay + diffR * 0.45f) * 1.05f) * 0.95f);
        d2[w2] = fb::safe(softClip((lp2 * decay - diffL * 0.35f) * 1.05f) * 0.95f);
        d3[w3] = fb::safe(softClip((lp3 * decay + diffR * 0.35f) * 1.05f) * 0.95f);

        if (++w0 >= kLen0) w0 = 0;
        if (++w1 >= kLen1) w1 = 0;
        if (++w2 >= kLen2) w2 = 0;
        if (++w3 >= kLen3) w3 = 0;

        outL = 0.55f * (r0 + r2);
        outR = 0.55f * (r1 + r3);
    }
};

// Resonant stereo comb filter in fast internal SRAM
struct SramComb {
    static constexpr int kMax = 1024;
    float buf[kMax]{};
    int w = 0;
    float lp = 0.0f;

    void reset() {
        for (int i = 0; i < kMax; ++i) buf[i] = 0.0f;
        w = 0;
        lp = 0.0f;
    }

    float process(float in, float delaySamples, float feedback) {
        const float d = std::max(12.0f, std::min(float(kMax - 4), delaySamples));
        const float delayed = readLinearMono(buf, kMax, float(w) - d);
        lp += (delayed - lp) * 0.55f;
        const float fbVal = std::max(-0.88f, std::min(0.88f, feedback));
        const float y = in + lp * fbVal;
        buf[w] = fb::safe(softClip(y * 0.9f));
        if (++w >= kMax) w = 0;
        // Level-match resonant buildup
        const float trim = 1.0f / (1.0f + 0.65f * std::fabs(fbVal));
        return y * trim;
    }
};

} // namespace detail

struct Engine {
    // External SDRAM pointers
    float* lookback = nullptr;
    float* locked   = nullptr;
    float* voiceBuf[2]{nullptr, nullptr};
    float* delayBuf = nullptr;

    // Fast SRAM DSP blocks
    fb::FractureSVF svfL, svfR;
    detail::SramComb combL, combR;
    detail::SramHaloReverb halo;

    float sr = 48000.0f;
    int lookWrite = 0;
    int lookValid = 0;
    int delayWrite = 0;
    int lockedFrames = 0;
    bool hasLockedSlice = false;
    bool hasLookbackAudio = false;
    int warmupSamples = 0;

    // Live capture state (when Capture = Live)
    bool liveCapturing = false;
    int liveTargetVoice = 0;
    int liveWritePos = 0;
    int liveTargetFrames = 4800;

    // Two overlapping one-shot pattern voices
    struct BurstVoice {
        bool active = false;
        bool isTriggered = false; // true = unleashed by Trigger stomp/hold; false = subtle continuous preset mode
        int sliceFrames = 4800;
        int stepIndex = 0;
        int totalSteps = 6;
        float stepSamplePos = 0.0f;
        float stepLengthSamples = 4800.0f;
        float baseStepSamples = 4800.0f;
        float readPos = 0.0f;
        float readStep = 1.0f;
        float readStart = 0.0f;
        float readWindow = 4800.0f;
        bool reverse = false;
        bool skipped = false;
        float pan = 0.5f;
        float stepGain = 1.0f;
        float voiceGain = 1.0f;
        int patternMode = 0;
        float pitchCurve = 0.5f;
        float glitchAmt = 0.0f;
    };
    BurstVoice voices[2];
    int nextVoice = 0;

    // Smoothed controls & modulation states
    float smoothMix = 0.72f;
    float smoothDelaySamples = 14400.0f;
    float smoothCutoff = 0.5f;
    float lfoPhase = 0.0f;
    float shValue = 0.0f;
    float burstEnv = 0.0f;
    float inputEnv = 0.0f;
    float prevInputEnv = 0.0f;
    float burstOutEnv = 0.0f;
    float autoTrigCooldown = 0.0f;
    float bgPulseTimer = 0.0f;
    float holdLoopTimer = 0.0f;
    float unleashEnv = 0.0f;
    bool prevHoldLoop = false;
    bool burstActive = false;

    fb::Random rng;

    void init(float* sdram, size_t totalFloats, float sampleRate) {
        sr = (sampleRate > 8000.0f) ? sampleRate : 48000.0f;
        if (sdram && totalFloats >= kTotalFloats) {
            lookback    = sdram;
            locked      = lookback + kLookbackFrames * 2;
            voiceBuf[0] = locked   + kSliceMaxFrames * 2;
            voiceBuf[1] = voiceBuf[0] + kSliceMaxFrames * 2;
            delayBuf    = voiceBuf[1] + kSliceMaxFrames * 2;
            for (size_t i = 0; i < kTotalFloats; ++i) sdram[i] = 0.0f;
        }
        svfL.reset(); svfR.reset();
        combL.reset(); combR.reset();
        halo.reset();
        lookWrite = 0;
        lookValid = 0;
        delayWrite = 0;
        lockedFrames = int(sr * 0.25f);
        hasLockedSlice = false;
        hasLookbackAudio = false;
        warmupSamples = 0;
        liveCapturing = false;
        liveWritePos = 0;
        voices[0] = {};
        voices[1] = {};
        nextVoice = 0;
        smoothMix = 0.72f;
        smoothDelaySamples = sr * 0.25f;
        smoothCutoff = 0.5f;
        lfoPhase = 0.0f;
        shValue = 0.0f;
        burstEnv = 0.0f;
        inputEnv = 0.0f;
        prevInputEnv = 0.0f;
        burstOutEnv = 0.0f;
        autoTrigCooldown = 0.0f;
        bgPulseTimer = 0.0f;
        holdLoopTimer = 0.0f;
        unleashEnv = 0.0f;
        prevHoldLoop = false;
        burstActive = false;
        rng.state = 0x5A3D91C3u;
    }

    float computeBaseStepSamples(const Params& p, float cvRateOffset) const {
        if (p.hasTapTempo) {
            // Map Pattern Rate to musical subdivisions of tap tempo
            static constexpr float kDivs[] = {2.0f, 1.5f, 1.0f, 0.75f, 0.5f, 0.375f, 0.25f, 0.125f};
            const float r = fb::clamp(p.patternRate + cvRateOffset * 0.25f);
            const int idx = std::min(7, int(r * 7.99f));
            return std::max(sr * 0.025f, std::min(sr * 1.5f, p.tapSeconds * kDivs[idx] * sr));
        }
        // Free rate: 0.75 s (slow) down to 0.045 s (fast ratchet)
        const float r = fb::clamp(p.patternRate + cvRateOffset * 0.35f);
        const float sec = 0.75f * std::pow(0.06f, r);
        return std::max(sr * 0.025f, std::min(sr * 1.2f, sec * sr));
    }

    int snapshotPreSlice(float* dst, int frames) {
        if (!lookback || !dst) return 64;
        const int avail = (lookValid > 64) ? lookValid : 64;
        const int n = std::max(64, std::min(std::min(int(kSliceMaxFrames), frames), avail));
        int start = lookWrite - n;
        for (int i = 0; i < n; ++i) {
            const int idx = detail::wrapIndex(start + i, int(kLookbackFrames));
            // 4 ms click-free Hann fade at both ends
            const int fadeLen = std::min(n / 4, int(sr * 0.004f));
            float win = 1.0f;
            if (i < fadeLen) {
                const float t = float(i) / float(std::max(1, fadeLen));
                win = 0.5f - 0.5f * std::cos(3.14159265f * t);
            } else if (i >= n - fadeLen) {
                const float t = float(n - 1 - i) / float(std::max(1, fadeLen));
                win = 0.5f - 0.5f * std::cos(3.14159265f * t);
            }
            dst[i * 2]     = lookback[idx * 2] * win;
            dst[i * 2 + 1] = lookback[idx * 2 + 1] * win;
        }
        return n;
    }

    void setupVoiceStep(BurstVoice& v, const Params& p, float cvPitchOffset, float cvGlitchOffset, float cvPanOffset) {
        const float effGlitch = fb::clamp(v.glitchAmt + cvGlitchOffset * 0.45f);
        const int s = v.stepIndex;
        const float progress = (v.totalSteps > 1) ? (float(s) / float(v.totalSteps - 1)) : 0.0f;

        // Pattern timing shape
        float stepDur = v.baseStepSamples;
        if (v.patternMode == 0) {
            // Accel: bouncing-ball ratchet (speeds up across the burst)
            const float factor = std::pow(0.42f, progress);
            stepDur = std::max(sr * 0.022f, v.baseStepSamples * factor);
        } else if (v.patternMode == 1) {
            // Groove: dotted-8th / Euclidean syncopation
            static constexpr float kGrooveMult[8] = {0.75f, 0.50f, 0.75f, 1.0f, 0.50f, 0.75f, 0.50f, 1.0f};
            stepDur = std::max(sr * 0.03f, v.baseStepSamples * kGrooveMult[s & 7]);
        } else {
            // Scatter: staggered overlapping granular bursts
            const float jitter = 0.55f + 0.90f * rng.next();
            stepDur = std::max(sr * 0.028f, v.baseStepSamples * jitter);
        }

        // Glitch micro-stutter ratchet on occasional steps
        if (effGlitch > 0.25f && rng.next() < effGlitch * 0.42f) {
            stepDur *= 0.5f;
        }
        v.stepLengthSamples = std::max(sr * 0.020f, std::min(sr * 1.4f, stepDur));
        v.stepSamplePos = 0.0f;

        // Step skip probability at high Glitch (never skip step 0!)
        v.skipped = (s > 0) && (effGlitch > 0.35f) && (rng.next() < (effGlitch - 0.30f) * 0.42f);

        // Pitch trajectory: noon (0.5) = flat, left = tape slow down, right = climb up
        const float curve = (v.pitchCurve - 0.5f) * 2.0f; // -1..+1
        float semitones = curve * 16.0f * progress;
        // Add Scatter / Glitch pitch jump
        if (v.patternMode == 2) {
            semitones += (rng.next() * 2.0f - 1.0f) * (4.0f + 10.0f * effGlitch);
        } else if (effGlitch > 0.45f && rng.next() < (effGlitch - 0.4f) * 0.5f) {
            semitones += (rng.next() > 0.5f) ? 12.0f : -12.0f;
        }
        // Add Page 3 CV -> Pitch
        semitones += cvPitchOffset * 14.0f;
        v.readStep = detail::quantizePitchRatio(semitones, p.quantizeMode);

        // Reverse probability driven by Glitch (and Scatter)
        const float revProb = effGlitch * 0.55f + ((v.patternMode == 2) ? 0.18f : 0.0f);
        v.reverse = (s > 0 || effGlitch > 0.65f) && (rng.next() < revProb);

        // Slice start offset (spray from Glitch + CV -> Slice Start)
        const float maxStart = std::max(0.0f, float(v.sliceFrames) * 0.65f);
        float startFrac = std::fabs(cvPitchOffset) * 0.45f;
        if (v.patternMode == 2 || effGlitch > 0.15f) {
            startFrac += rng.next() * (0.25f + 0.55f * effGlitch);
        }
        startFrac = std::min(0.75f, startFrac);
        v.readStart = startFrac * maxStart;
        v.readWindow = std::max(float(std::min(v.sliceFrames, int(sr * 0.020f))),
                                float(v.sliceFrames) - v.readStart);
        v.readPos = v.reverse ? (v.readStart + v.readWindow - 1.0f) : v.readStart;

        // Stereo pan: alternating for Groove, sweeping for Accel, wide scatter for Scatter
        float basePan = 0.5f;
        if (v.patternMode == 0) {
            basePan = 0.18f + 0.64f * ((s & 1) ? (1.0f - progress) : progress);
        } else if (v.patternMode == 1) {
            basePan = (s & 1) ? 0.80f : 0.20f;
        } else {
            basePan = 0.10f + 0.80f * rng.next();
        }
        // Scale pan excursion by Stereo Spread + CV Pan
        const float spreadAmt = 0.25f + 0.75f * p.spread;
        v.pan = fb::clamp(0.5f + (basePan - 0.5f) * spreadAmt + cvPanOffset * 0.35f);

        // Natural per-step amplitude taper
        v.stepGain = (v.patternMode == 0)
            ? (1.0f - 0.35f * progress)
            : ((v.patternMode == 1 && (s % 3 == 0)) ? 1.05f : 0.90f);
    }

    void triggerBurst(const Params& p, float cvPitchOffset, float cvGlitchOffset, float cvPanOffset, float cvRateOffset, bool unleashed) {
        if (!lookback || !locked || !voiceBuf[0] || !voiceBuf[1]) return;

        // Slice length: 15 ms .. 1.5 s exponential
        const float sliceSec = 0.015f * std::pow(100.0f, fb::clamp(p.sliceLength));
        const int reqFrames = std::max(int(sr * 0.015f), std::min(int(kSliceMaxFrames), int(sliceSec * sr)));

        const int vi = nextVoice;
        nextVoice ^= 1;
        BurstVoice& v = voices[vi];
        v = {};
        v.active = true;
        v.isTriggered = unleashed;
        v.patternMode = p.patternMode;
        v.pitchCurve = p.pitchCurve;
        // Normal engaged mode plays the real preset with controlled glitch;
        // Trigger unleashes the same preset with extra glitch, punch & trails!
        v.glitchAmt = unleashed ? fb::clamp(p.glitch + 0.26f) : (p.glitch * 0.58f);
        v.totalSteps = 2 + int(fb::clamp(p.burstLength) * 14.0f + 0.5f); // 2..16 steps
        v.baseStepSamples = computeBaseStepSamples(p, cvRateOffset);
        v.voiceGain = unleashed ? 1.24f : 0.78f;

        if (p.captureMode == 2 && hasLockedSlice) {
            // Lock: re-trigger the exact frozen locked slice
            v.sliceFrames = std::min(lockedFrames, reqFrames);
            if (v.sliceFrames < 64) v.sliceFrames = lockedFrames;
            for (int i = 0; i < v.sliceFrames * 2; ++i) {
                voiceBuf[vi][i] = locked[i];
            }
        } else if (p.captureMode == 1) {
            // Live: capture incoming audio immediately after stomp (pre-seed with short lookback so step 0 isn't silent)
            snapshotPreSlice(voiceBuf[vi], reqFrames);
            v.sliceFrames = reqFrames;
            liveCapturing = true;
            liveTargetVoice = vi;
            liveWritePos = 0;
            liveTargetFrames = reqFrames;
            // Also update locked slice so flipping to Lock later keeps it
            for (int i = 0; i < reqFrames * 2; ++i) locked[i] = voiceBuf[vi][i];
            lockedFrames = reqFrames;
            hasLockedSlice = true;
        } else {
            // Pre (or first-time Lock): snapshot immediately from 4s lookback ring
            const int captured = snapshotPreSlice(voiceBuf[vi], reqFrames);
            v.sliceFrames = captured;
            for (int i = 0; i < captured * 2; ++i) locked[i] = voiceBuf[vi][i];
            lockedFrames = captured;
            hasLockedSlice = true;
        }

        // Fire Burst Envelope (Page 3 Mod Source = Burst Env)
        burstEnv = 1.0f;
        setupVoiceStep(v, p, cvPitchOffset, cvGlitchOffset, cvPanOffset);
    }

    void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        if (!lookback || !delayBuf) {
            outL = inL; outR = inR;
            return;
        }

        // 1. Always write stereo input into the 4-second lookback ring buffer
        lookback[lookWrite * 2]     = inL;
        lookback[lookWrite * 2 + 1] = inR;
        if (++lookWrite >= int(kLookbackFrames)) lookWrite = 0;
        if (lookValid < int(kLookbackFrames)) ++lookValid;

        // If Live capture is armed, record post-stomp audio into the active voice & lock buffer
        if (liveCapturing) {
            const int fadeLen = std::min(liveTargetFrames / 4, int(sr * 0.004f));
            float win = 1.0f;
            if (liveWritePos < fadeLen) {
                const float t = float(liveWritePos) / float(std::max(1, fadeLen));
                win = 0.5f - 0.5f * std::cos(3.14159265f * t);
            } else if (liveWritePos >= liveTargetFrames - fadeLen) {
                const float t = float(liveTargetFrames - 1 - liveWritePos) / float(std::max(1, fadeLen));
                win = 0.5f - 0.5f * std::cos(3.14159265f * t);
            }
            const float sL = inL * win;
            const float sR = inR * win;
            voiceBuf[liveTargetVoice][liveWritePos * 2]     = sL;
            voiceBuf[liveTargetVoice][liveWritePos * 2 + 1] = sR;
            locked[liveWritePos * 2]     = sL;
            locked[liveWritePos * 2 + 1] = sR;
            if (++liveWritePos >= liveTargetFrames) {
                liveCapturing = false;
            }
        }

        // 2. Input envelope follower (fast attack, musical release)
        const float monoAbs = 0.5f * (std::fabs(inL) + std::fabs(inR));
        if (monoAbs > 0.006f) {
            if (warmupSamples < int(sr * 0.08f)) ++warmupSamples;
            else hasLookbackAudio = true;
        }
        const float atkCoeff = 0.008f;
        const float relCoeff = 0.00035f;
        prevInputEnv = inputEnv;
        inputEnv += (monoAbs - inputEnv) * ((monoAbs > inputEnv) ? atkCoeff : relCoeff);

        // 3. Page 3 Eurorack CV Matrix
        // Cross-Mod feeds burst/tail energy into Mod Rate & pitch
        const float baseModHz = p.hasTapTempo
            ? (1.0f / std::max(0.12f, p.tapSeconds)) * (0.25f + 3.75f * p.modRate)
            : (0.08f * std::pow(220.0f, p.modRate));
        const float modHz = std::min(22.0f, baseModHz * (1.0f + p.crossMod * 3.2f * burstOutEnv));

        lfoPhase += modHz / sr;
        if (lfoPhase >= 1.0f) {
            lfoPhase -= 1.0f;
            shValue = rng.next() * 2.0f - 1.0f;
        }
        burstEnv *= (1.0f - (1.8f / sr));
        if (burstEnv < 1e-5f) burstEnv = 0.0f;

        float modSignal = 0.0f;
        if (p.modSource == 0) {
            modSignal = std::sin(6.2831853f * lfoPhase);
        } else if (p.modSource == 1) {
            modSignal = shValue;
        } else {
            modSignal = burstEnv * 2.0f - 0.5f;
        }

        const float cvPitchAmt  = (p.cvPitch  - 0.5f) * 2.0f; // -1..+1
        const float cvFilterAmt = (p.cvFilter - 0.5f) * 2.0f;
        const float cvGlitchAmt = (p.cvGlitch - 0.5f) * 2.0f;
        const float envAmt      = (p.envFollow - 0.5f) * 2.0f; // <0 duck, >0 auto-trig/slam

        const float cvPitchVal  = modSignal * cvPitchAmt + p.crossMod * burstOutEnv * 0.45f;
        const float cvFilterVal = modSignal * cvFilterAmt + std::max(0.0f, envAmt) * inputEnv * 1.4f;
        const float cvGlitchVal = modSignal * cvGlitchAmt;
        const float cvRateVal   = modSignal * cvGlitchAmt * 0.5f;
        const float cvPanVal    = modSignal * cvFilterAmt * 0.65f;

        // Ducking factor when Input Env Follower is counter-clockwise
        float duckGain = 1.0f;
        if (envAmt < -0.08f) {
            const float duckDepth = std::min(1.0f, (-envAmt - 0.08f) * 1.15f);
            duckGain = std::max(0.14f, 1.0f - duckDepth * std::min(1.0f, inputEnv * 6.5f));
        }

        // 4. Triggering:
        //    - Manual Trigger stomp / Hold-Loop unleashes the preset at full glory (louder mix, more glitch, bigger trails).
        //    - In normal engaged mode, the exact same preset runs continuously at a musical playable level while you play!
        if (autoTrigCooldown > 0.0f) autoTrigCooldown -= 1.0f / sr;
        if (bgPulseTimer > 0.0f) bgPulseTimer -= 1.0f / sr;

        bool manualUnleash = p.engaged && p.triggerPulse;
        // Hold-to-loop re-triggers continuously on step rhythm while right footswitch is held
        if (p.engaged && p.holdLoop) {
            if (!prevHoldLoop) {
                manualUnleash = true;
                holdLoopTimer = computeBaseStepSamples(p, cvRateVal) * 2.0f;
            } else {
                holdLoopTimer -= 1.0f;
                if (holdLoopTimer <= 0.0f) {
                    manualUnleash = true;
                    holdLoopTimer = std::max(sr * 0.12f, computeBaseStepSamples(p, cvRateVal) * 2.0f);
                }
            }
        }
        prevHoldLoop = p.engaged && p.holdLoop;

        // Optional hands-free unleash on hard strums only when Input Env Follower is pushed past 0.85
        if (p.engaged && envAmt > 0.70f && hasLookbackAudio && autoTrigCooldown <= 0.0f) {
            const float thresh = 0.055f - 0.030f * std::min(1.0f, (envAmt - 0.70f) / 0.30f);
            const float delta = inputEnv - prevInputEnv;
            if (inputEnv > thresh && delta > 0.00018f) {
                manualUnleash = true;
                autoTrigCooldown = std::max(0.28f, computeBaseStepSamples(p, 0.0f) * 2.6f / sr);
            }
        }

        if (manualUnleash) {
            triggerBurst(p, cvPitchVal, cvGlitchVal, cvPanVal, cvRateVal, true);
        } else if (p.engaged && hasLookbackAudio && inputEnv > 0.010f && bgPulseTimer <= 0.0f) {
            // Subtle continuous preset voice: uses the exact dialed-in preset settings at a musical level
            const bool anyRunning = voices[0].active || voices[1].active;
            if (!anyRunning) {
                triggerBurst(p, cvPitchVal, cvGlitchVal, cvPanVal, cvRateVal, false);
                bgPulseTimer = std::max(0.22f, computeBaseStepSamples(p, 0.0f) * 2.0f / sr);
            }
        }

        // 5. Render two overlapping one-shot burst voices
        float burstL = 0.0f, burstR = 0.0f;
        bool anyUnleashed = false;
        for (int vi = 0; vi < 2; ++vi) {
            BurstVoice& v = voices[vi];
            if (!v.active) continue;
            if (v.isTriggered) anyUnleashed = true;

            if (!v.skipped) {
                float sL = 0.0f, sR = 0.0f;
                detail::readLinearStereo(voiceBuf[vi], v.sliceFrames, v.readPos, sL, sR);

                // Smooth Hann-like step envelope (click-free 3.5 ms edges)
                const float fade = std::min(v.stepLengthSamples * 0.25f, sr * 0.0035f);
                float env = 1.0f;
                if (v.stepSamplePos < fade) {
                    env = v.stepSamplePos / std::max(1.0f, fade);
                } else if (v.stepSamplePos > v.stepLengthSamples - fade) {
                    env = (v.stepLengthSamples - v.stepSamplePos) / std::max(1.0f, fade);
                }
                env = fb::clamp(env);

                // Equal-power-ish stereo pan
                const float gL = std::sqrt(1.0f - v.pan) * 1.414f;
                const float gR = std::sqrt(v.pan) * 1.414f;
                const float mono = 0.5f * (sL + sR);
                const float pannedL = (sL * 0.65f + mono * 0.35f) * gL;
                const float pannedR = (sR * 0.65f + mono * 0.35f) * gR;

                burstL += pannedL * env * v.stepGain * v.voiceGain;
                burstR += pannedR * env * v.stepGain * v.voiceGain;
            }

            // Advance playhead inside slice window (loop within window if step > window)
            if (v.reverse) {
                v.readPos -= v.readStep;
                if (v.readPos < v.readStart) v.readPos += v.readWindow;
            } else {
                v.readPos += v.readStep;
                if (v.readPos >= v.readStart + v.readWindow) v.readPos -= v.readWindow;
            }

            v.stepSamplePos += 1.0f;
            if (v.stepSamplePos >= v.stepLengthSamples) {
                v.stepIndex++;
                if (v.stepIndex >= v.totalSteps) {
                    v.active = false;
                } else {
                    setupVoiceStep(v, p, cvPitchVal, cvGlitchVal, cvPanVal);
                }
            }
        }
        burstActive = anyUnleashed;

        // Smooth unleash envelope: 0.0 = musical playable preset level, 1.0 = Triggered burst (louder, glitchier, bigger trails)
        const float unleashTarget = (p.engaged && (anyUnleashed || p.holdLoop || p.freeze)) ? 1.0f : 0.0f;
        const float unleashCoeff = (unleashTarget > unleashEnv) ? (1.0f / (sr * 0.012f)) : (1.0f / (sr * 0.70f));
        unleashEnv += (unleashTarget - unleashEnv) * unleashCoeff;

        // Track burst audio envelope for Cross-Mod
        const float bAbs = 0.5f * (std::fabs(burstL) + std::fabs(burstR));
        burstOutEnv += (bAbs - burstOutEnv) * ((bAbs > burstOutEnv) ? 0.006f : 0.00025f);

        // 6. Page 2: Reroutable Space & Grit Block (Delay + Filter/Grit + SRAM Halo)
        // Delay time (with Tap Tempo sync if active)
        float targetDelaySamples = 0.0f;
        if (p.hasTapTempo) {
            static constexpr float kDelayDivs[] = {2.0f, 1.5f, 1.0f, 0.75f, 0.5f, 0.375f, 0.25f};
            const int di = std::min(6, int(p.delayTime * 6.99f));
            targetDelaySamples = p.tapSeconds * kDelayDivs[di] * sr;
        } else {
            const float dSec = 0.025f + std::pow(p.delayTime, 1.6f) * 1.15f;
            targetDelaySamples = dSec * sr;
        }
        targetDelaySamples = std::max(sr * 0.015f, std::min(float(kDelayMaxFrames - 16), targetDelaySamples));
        smoothDelaySamples += (targetDelaySamples - smoothDelaySamples) * 0.0012f;

        // Stereo spread creates musical L/R delay offset (ping-pong feel)
        const float spreadOffset = (p.spread - 0.5f) * 0.38f; // -0.19..+0.19
        const float dSamplesL = std::max(sr * 0.012f, std::min(float(kDelayMaxFrames - 8), smoothDelaySamples * (1.0f - spreadOffset)));
        const float dSamplesR = std::max(sr * 0.012f, std::min(float(kDelayMaxFrames - 8), smoothDelaySamples * (1.0f + spreadOffset)));

        // Read stereo delay taps
        float delL = 0.0f, delR = 0.0f;
        {
            float tmpR = 0.0f, tmpL = 0.0f;
            detail::readLinearStereo(delayBuf, int(kDelayMaxFrames), float(delayWrite) - dSamplesL, delL, tmpR);
            detail::readLinearStereo(delayBuf, int(kDelayMaxFrames), float(delayWrite) - dSamplesR, tmpL, delR);
        }

        // Filter & Grit helper lambda (shared across Post / Loop / Split routings)
        // In normal engaged mode, grit & resonance stay musical; when Triggered, full intensity unleashes!
        const float effResGrit = p.resGrit * (0.45f + 0.55f * unleashEnv);
        smoothCutoff += (fb::clamp(p.filterCut + cvFilterVal * (0.14f + 0.22f * unleashEnv)) - smoothCutoff) * 0.0025f;
        const float gritDrive = 1.0f + effResGrit * 3.8f;
        const float svfRes    = 0.15f + effResGrit * 1.55f;

        auto applyFilterGrit = [&](float xL, float xR, float& yL, float& yR) {
            if (p.filterType == 0) {
                // DJ LP-HP: center (0.46..0.54) open, left = lowpass, right = highpass
                if (smoothCutoff < 0.48f) {
                    const float norm = smoothCutoff / 0.48f;
                    const float fc = 140.0f * std::pow(100.0f, norm); // 140 Hz .. 14 kHz
                    yL = svfL.processDriven(xL, fc, svfRes, gritDrive, 0, sr);
                    yR = svfR.processDriven(xR, fc, svfRes, gritDrive, 0, sr);
                } else if (smoothCutoff > 0.52f) {
                    const float norm = (smoothCutoff - 0.52f) / 0.48f;
                    const float fc = 65.0f * std::pow(95.0f, norm); // 65 Hz .. 6.2 kHz
                    yL = svfL.processDriven(xL, fc, svfRes, gritDrive, 1, sr);
                    yR = svfR.processDriven(xR, fc, svfRes, gritDrive, 1, sr);
                } else {
                    // Open center with gentle grit if Res/Grit is turned up
                    const float g = 1.0f + effResGrit * 1.4f;
                    yL = detail::softClip(xL * g) / (0.65f + 0.35f * g);
                    yR = detail::softClip(xR * g) / (0.65f + 0.35f * g);
                }
            } else if (p.filterType == 1) {
                // Resonant Bandpass
                const float fc = 120.0f * std::pow(65.0f, smoothCutoff); // 120 Hz .. 7.8 kHz
                yL = svfL.processDriven(xL, fc, std::min(1.80f, svfRes + 0.25f), gritDrive, 2, sr);
                yR = svfR.processDriven(xR, fc, std::min(1.80f, svfRes + 0.25f), gritDrive, 2, sr);
            } else {
                // Resonant Comb Filter (tuned 55 Hz .. 1.4 kHz)
                const float hz = 55.0f * std::pow(25.0f, smoothCutoff);
                const float dSamp = sr / hz;
                const float combFb = 0.22f + 0.62f * effResGrit;
                const float g = 1.0f + effResGrit * 1.8f;
                const float dInL = detail::softClip(xL * g) / (0.6f + 0.4f * g);
                const float dInR = detail::softClip(xR * g) / (0.6f + 0.4f * g);
                yL = combL.process(dInL, dSamp, combFb);
                yR = combR.process(dInR, dSamp * (1.0f + 0.015f * p.spread), combFb);
            }
        };

        // Preset's own slice/pattern/pitch voice feeds the Space block directly;
        // Triggering boosts delay feedback & Halo trails so the unleashed burst blooms and trails back down smoothly!
        const float burstFeedL = p.engaged ? burstL : 0.0f;
        const float burstFeedR = p.engaged ? burstR : 0.0f;
        const float effHalo = fb::clamp(p.halo * (0.65f + 0.35f * unleashEnv) + 0.16f * unleashEnv);
        const float baseFb = 0.08f + 0.84f * p.feedback;
        const float fbGain = p.freeze ? 0.992f : std::min(0.93f, baseFb * (0.68f + 0.32f * unleashEnv) + 0.09f * unleashEnv);
        const float crossPing = p.spread * 0.55f;

        float fbL = delL * (1.0f - crossPing) + delR * crossPing;
        float fbR = delR * (1.0f - crossPing) + delL * crossPing;

        float wetL = 0.0f, wetR = 0.0f;

        if (p.routeMode == 0) {
            // POST: Burst -> Delay -> Filter/Grit -> Halo Reverb
            const float writeL = p.freeze ? fbL : (burstFeedL + fbL * fbGain);
            const float writeR = p.freeze ? fbR : (burstFeedR + fbR * fbGain);
            delayBuf[delayWrite * 2]     = fb::safe(detail::softClip(writeL));
            delayBuf[delayWrite * 2 + 1] = fb::safe(detail::softClip(writeR));

            const float preL = burstFeedL * 0.85f + delL * 0.72f;
            const float preR = burstFeedR * 0.85f + delR * 0.72f;
            float fL = 0.0f, fR = 0.0f;
            applyFilterGrit(preL, preR, fL, fR);

            float hL = 0.0f, hR = 0.0f;
            halo.process(fL, fR, effHalo, p.freeze, sr, hL, hR);
            wetL = fL * (1.0f - effHalo * 0.45f) + hL * (effHalo * 1.15f);
            wetR = fR * (1.0f - effHalo * 0.45f) + hR * (effHalo * 1.15f);
        } else if (p.routeMode == 1) {
            // LOOP: Filter/Grit + Halo inside the feedback loop!
            float fL = 0.0f, fR = 0.0f;
            applyFilterGrit(fbL, fbR, fL, fR);
            float hL = 0.0f, hR = 0.0f;
            halo.process(fL * 0.75f + burstFeedL * 0.35f, fR * 0.75f + burstFeedR * 0.35f, effHalo, p.freeze, sr, hL, hR);

            const float loopL = fL * (1.0f - effHalo * 0.45f) + hL * (effHalo * 0.65f);
            const float loopR = fR * (1.0f - effHalo * 0.45f) + hR * (effHalo * 0.65f);

            const float writeL = p.freeze ? loopL : (burstFeedL + loopL * fbGain * 0.94f);
            const float writeR = p.freeze ? loopR : (burstFeedR + loopR * fbGain * 0.94f);
            delayBuf[delayWrite * 2]     = fb::safe(detail::softClip(writeL));
            delayBuf[delayWrite * 2 + 1] = fb::safe(detail::softClip(writeR));

            wetL = burstFeedL * 0.75f + loopL * 0.85f + hL * (effHalo * 0.55f);
            wetR = burstFeedR * 0.75f + loopR * 0.85f + hR * (effHalo * 0.55f);
        } else {
            // SPLIT (Parallel): Crisp centered stutters + wide filtered/smeared stereo delay & Halo sides
            const float writeL = p.freeze ? fbL : (burstFeedL + fbL * fbGain);
            const float writeR = p.freeze ? fbR : (burstFeedR + fbR * fbGain);
            delayBuf[delayWrite * 2]     = fb::safe(detail::softClip(writeL));
            delayBuf[delayWrite * 2 + 1] = fb::safe(detail::softClip(writeR));

            float fL = 0.0f, fR = 0.0f;
            applyFilterGrit(delL, delR, fL, fR);
            float hL = 0.0f, hR = 0.0f;
            halo.process(fL, fR, effHalo, p.freeze, sr, hL, hR);

            const float sideL = fL * 0.65f + hL * (effHalo * 1.10f);
            const float sideR = fR * 0.65f + hR * (effHalo * 1.10f);
            // Crisp center burst + wide space sides
            const float crispMono = 0.5f * (burstFeedL + burstFeedR);
            wetL = crispMono * 0.78f + sideL * 0.85f;
            wetR = crispMono * 0.78f + sideR * 0.85f;
        }

        if (++delayWrite >= int(kDelayMaxFrames)) delayWrite = 0;

        // Apply Input Env Ducking to the wet path
        wetL *= duckGain;
        wetR *= duckGain;

        // 7. True wet/dry blend with snapped endpoints + trails-enabled bypass
        const float targetMix = fb::clamp(p.mix);
        smoothMix += (targetMix - smoothMix) * 0.002f;
        if (std::fabs(targetMix - smoothMix) < 0.0002f) smoothMix = targetMix;

        if (!p.engaged) {
            // Trails-enabled bypass: dry passes untouched while existing tails fade out naturally
            outL = fb::safe(inL + wetL * smoothMix * 0.85f);
            outR = fb::safe(inR + wetR * smoothMix * 0.85f);
        } else {
            // Normal engaged mode: your dry guitar stays clear while the preset's own sound rides underneath (~48% wet scale).
            // Triggered burst: swells out front (up to 130% wet scale) with extra glitch & long delay/Halo trails!
            const float idleWetScale = 0.48f + 0.82f * unleashEnv;
            const float dryGain = (smoothMix >= 0.999f) ? 0.0f : (1.0f - smoothMix * (0.14f + 0.52f * unleashEnv));
            const float wetGain = (smoothMix <= 0.001f) ? 0.0f : (smoothMix * idleWetScale);
            outL = fb::safe(detail::softClip((inL * dryGain + wetL * wetGain) * 0.95f));
            outR = fb::safe(detail::softClip((inR * dryGain + wetR * wetGain) * 0.95f));
        }
    }
};

} // namespace hhshard
