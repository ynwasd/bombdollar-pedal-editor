#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "../shared/control-input.h"
#include "../shared/fracture-svf.h"

namespace hhcutsequence {

constexpr size_t kStutterFrames = 48000; // 1.0 s per channel at 48 kHz
constexpr size_t kDelayFrames   = 48000; // 1.0 s per channel at 48 kHz
constexpr size_t kTotalFrames   = (kStutterFrames + kDelayFrames) * 2;

struct Params {
    // Page 0 (Up · Main) — 6 Core Performance Knobs (Standard Layout v2)
    float size       = 0.35f; // Knob 1: Buffer Size (1 ms .. 1000 ms, log-skewed)
    float repeats    = 0.32f; // Knob 2: Buffer Repeats (0 = bypass stutter, 1..100 repeats)
    float mix        = 0.72f; // Knob 3: Global Dry/Wet Mix (always Knob 3)
    float speed      = 0.75f; // Knob 4: Buffer Speed Ratio (-2.00x .. +2.00x; 0.25=-1x, 0.75=+1x)
    float filter     = 0.52f; // Knob 5: 4x Leapfrog SVF Cutoff (20 Hz .. 15,000 Hz, log-skewed)
    float level      = 0.55f; // Knob 6: Output Level (-6 dB .. +12 dB; 0.50 = +3 dB punchy unity)

    // Page 1 (Center · Shape) — Resonance, Delay & Buffer Bipolar Mod Depths
    float resonance  = 0.68f; // Knob 1: 4x SVF Resonance (0..100% -> 0.0 .. 1.60 in Fracture SVF)
    float delayTime  = 0.28f; // Knob 2: Delay Time (1 ms .. 1000 ms with 600 ms tape-inertia glide)
    float delayFb    = 0.55f; // Knob 3: Delay Feedback (0..100% scaled by 0.96f cap)
    float delayMix   = 0.48f; // Knob 4: Delay Sub-Mix (0..100%)
    float sizeMod    = 0.50f; // Knob 5: Bipolar LFO 1 -> Buffer Size Mod (0.0=-100%, 0.5=0%, 1.0=+100%)
    float speedMod   = 0.50f; // Knob 6: Bipolar LFO 1 -> Buffer Speed Mod (0.0=-100%, 0.5=0%, 1.0=+100%)

    // Page 2 (Down · Mod & Presets) — 3 Independent LFO Rates & Filter/Delay/Repeats Bipolar Mods
    float lfo1Rate   = 0.35f; // Knob 1: Buffer LFO 1 Rate (0.05 Hz .. 32 Hz)
    float lfo2Rate   = 0.28f; // Knob 2: Filter LFO 2 Rate (0.05 Hz .. 32 Hz)
    float filterMod  = 0.50f; // Knob 3: Bipolar LFO 2 -> Filter Cutoff Mod (0.0=-100%, 0.5=0%, 1.0=+100%)
    float lfo3Rate   = 0.24f; // Knob 4: Delay LFO 3 Rate (0.05 Hz .. 32 Hz)
    float delayMod   = 0.50f; // Knob 5: Bipolar LFO 3 -> Delay Time Mod (0.0=-100%, 0.5=0%, 1.0=+100%)
    float repMod     = 0.50f; // Knob 6: Bipolar LFO 1 -> Buffer Repeats Mod (0.0=-100%, 0.5=0%, 1.0=+100%)

    // 4 Switch Banks:
    // switches[0] (Middle toggle across pages): Filter Type (0=LP, 1=BP, 2=HP / Notch)
    // switches[1] (Page 0 Right toggle): Chain Order A/B (0=B->F->D, 1=B->D->F, 2=F->B->D)
    // switches[2] (Page 1 Right toggle): LFO 1 & 2 Wave Family (0=Smooth Drift/S&H, 1=Sine/Tri, 2=Saw/Square)
    // switches[3] (Page 2 Right toggle): LFO 3 Wave & Order Bank (0=Drift + Orders 1-3, 1=Sine + Orders 4-6 [F->D->B, D->F->B, D->B->F], 2=S&H + Notch Filter)
    int filterType   = 0;
    int orderSelect  = 0;
    int lfo12Wave    = 0;
    int lfo3AndBank  = 0;

    bool freeze      = false; // Right footswitch hold locks current stutter slice
    bool reslice     = false; // Right footswitch tap forces immediate fresh slice capture
};

// Map 0..1 Speed knob to [-2.0, +2.0] with smooth musical response:
// 0.00 -> -2.0x, 0.25 -> -1.0x, 0.50 -> +0.5x, 0.75 -> +1.0x, 1.00 -> +2.0x
inline float mapStutterRatio(float norm) {
    const float k = fb::clamp(norm);
    if (k < 0.42f) {
        // Reverse range: 0.0 -> -2.0x, 0.25 -> -1.0x, 0.42 -> -0.32x
        return -2.0f + (k / 0.42f) * 1.68f;
    }
    // Forward range: 0.42 -> +0.32x, 0.75 -> +1.0x, 1.00 -> +2.0x
    if (k < 0.75f) {
        return 0.32f + ((k - 0.42f) / 0.33f) * 0.68f;
    }
    return 1.0f + ((k - 0.75f) / 0.25f) * 1.0f;
}

inline float unmapStutterRatio(float ratio) {
    if (ratio < 0.0f) {
        const float r = std::max(-2.0f, std::min(-0.32f, ratio));
        return ((r + 2.0f) / 1.68f) * 0.42f;
    }
    const float r = std::max(0.32f, std::min(2.0f, ratio));
    if (r <= 1.0f) {
        return 0.42f + ((r - 0.32f) / 0.68f) * 0.33f;
    }
    return 0.75f + ((r - 1.0f) / 1.0f) * 0.25f;
}

// Convert bipolar knob [0..1] (0.5 = center 0%) to [-1.0 .. +1.0]
inline float bipolarDepth(float knob01) {
    const float b = (fb::clamp(knob01) - 0.5f) * 2.0f;
    return (std::fabs(b) < 0.03f) ? 0.0f : b;
}

// Direct port of fracture::LowFrequencyOscillator::processSample (0x0003756c)
// Supports all 7 Fracture waveforms:
// 0 = Sine, 1 = Triangle, 2 = Saw Up, 3 = Saw Down, 4 = Square,
// 5 = Sample & Hold (stepped LCG random),
// 6 = Full-Cycle Linearly-Interpolated Random Drift (ramps smoothly across the entire LFO period!)
struct FractureLFO {
    float phase = 0.0f;
    float shTarget = 0.0f;
    float driftCurrent = 0.0f;
    float driftStep = 0.0f;
    int driftSamplesLeft = 0;
    uint64_t lcgState = 0x5DEECE66DULL;

    void reset(uint64_t seed, float initPhase = 0.0f) {
        phase = initPhase;
        shTarget = 0.0f;
        driftCurrent = 0.0f;
        driftStep = 0.0f;
        driftSamplesLeft = 0;
        lcgState = seed ? seed : 0x5DEECE66DULL;
    }

    // Exact 48-bit LCG from Fracture 0x379c4: x = (x * 0x5DEECE66D + 11) & 0xFFFFFFFFFFFF
    float nextRandBipolar() {
        lcgState = (lcgState * 0x5DEECE66DULL + 11ULL) & 0xFFFFFFFFFFFFULL;
        const uint32_t hi = static_cast<uint32_t>(lcgState >> 16);
        const float u = static_cast<float>(hi) * 2.3283064365386963e-10f; // 2^-32
        return std::max(-1.0f, std::min(0.999999f, u * 2.0f - 1.0f));
    }

    float process(float freqHz, int wave, float sr) {
        const float hz = std::max(0.03f, std::min(32.0f, freqHz));
        const float inc = hz / sr;
        const float prevPhase = phase;
        phase += inc;
        if (phase >= 1.0f) {
            phase -= 1.0f;
        }

        // On cycle wrap (phase < prevPhase), pick new random target and compute full-period linear ramp
        if (phase < prevPhase || driftSamplesLeft <= 0) {
            shTarget = nextRandBipolar();
            const int periodSamples = std::max(1, static_cast<int>(sr / hz));
            driftSamplesLeft = periodSamples;
            driftStep = (shTarget - driftCurrent) / static_cast<float>(periodSamples);
        }

        if (driftSamplesLeft > 0) {
            driftSamplesLeft -= 1;
            driftCurrent = std::max(-1.0f, std::min(1.0f, driftCurrent + driftStep));
        }

        switch (wave) {
            case 0: // Sine
                return fb::fastSinTurn(phase);
            case 1: // Triangle
                return 1.0f - 4.0f * std::fabs(phase - 0.5f);
            case 2: // Saw Up
                return 2.0f * phase - 1.0f;
            case 3: // Saw Down
                return 1.0f - 2.0f * phase;
            case 4: // Square
                return (phase < 0.5f) ? 1.0f : -1.0f;
            case 5: // Stepped Sample & Hold (with 1.5 ms micro-declick)
                return shTarget;
            default: // 6: Full-Cycle Ramp-Interpolated Random Drift (Fracture's secret modulation glue!)
                return driftCurrent;
        }
    }
};

// Direct port of fracture::Stutter::processSample (0x00037c50) with circular history & click-free seam window
struct FractureStutter {
    float* buf = nullptr;
    int maxFrames = 0;
    int ringWrite = 0;
    int sliceAnchor = 0;
    float readPos = 0.0f;
    int repeatCount = 0;
    int activeSliceFrames = 2400;
    float capturedEnergy = 0.0f;
    float inputEnv = 0.0f;

    void init(float* memory, int frames) {
        buf = memory;
        maxFrames = frames;
        reset();
    }

    void reset() {
        if (buf && maxFrames > 0) {
            std::memset(buf, 0, size_t(maxFrames) * sizeof(float));
        }
        ringWrite = 0;
        sliceAnchor = 0;
        readPos = 0.0f;
        repeatCount = 0;
        activeSliceFrames = 2400;
        capturedEnergy = 0.0f;
        inputEnv = 0.0f;
    }

    void triggerReslice() {
        readPos = 0.0f;
        repeatCount = 0;
        capturedEnergy = 0.0f;
    }

    void captureSlice(int loopSamples, float baseRatio) {
        activeSliceFrames = std::max(64, std::min(maxFrames - 16, loopSamples));
        sliceAnchor = (ringWrite + maxFrames - activeSliceFrames) % maxFrames;
        readPos = (baseRatio < 0.0f) ? float(activeSliceFrames - 1) : 0.0f;
        repeatCount = 0;
        capturedEnergy = inputEnv;
    }

    float processSample(float input, float baseSizeMs, float baseRatio, int baseRepeats,
                        float lfo1, float sizeModDepth, float ratioModDepth, float repModDepth,
                        bool freeze, float sr) {
        if (!buf || maxFrames < 128) {
            return input;
        }

        const float absIn = std::fabs(input);
        inputEnv += (absIn - inputEnv) * (absIn > inputEnv ? 0.05f : 0.001f);

        // Always keep circular buffer warm unless frozen
        if (!freeze) {
            buf[ringWrite] = input;
            ringWrite = (ringWrite + 1) % maxFrames;
        }

        if (baseRepeats <= 0 && !freeze) {
            return input;
        }

        // Exact Fracture Stutter modulation equations (lines 437-463 of fracture_dsp.txt):
        // fVar8 = baseSize + sizeMod * lfo1 * baseSize
        float modSizeMs = baseSizeMs + sizeModDepth * lfo1 * baseSizeMs;
        modSizeMs = std::max(1.5f, std::min(980.0f, modSizeMs));
        int loopSamples = int(sr * modSizeMs * 0.001f);
        loopSamples = std::max(64, std::min(maxFrames - 16, loopSamples));

        // uVar4 = baseRepeats + int(repMod * lfo1 * baseRepeats), clamped to [1, 1023]
        int targetRepeats = baseRepeats + int(repModDepth * lfo1 * float(baseRepeats));
        targetRepeats = std::max(1, std::min(256, targetRepeats));

        // Re-anchor immediately if current slice was captured during silence and a note arrives
        if (!freeze && capturedEnergy < 0.006f) {
            if (inputEnv > 0.006f) {
                captureSlice(loopSamples, baseRatio);
            } else {
                return input;
            }
        }

        // In Fracture, loopSamples is live-modulated on every sample (creating rubbery pitch/window morphs!)
        const int sliceLen = freeze ? std::max(64, activeSliceFrames) : loopSamples;

        float rIdx = readPos;
        if (rIdx < 0.0f) rIdx = 0.0f;
        if (rIdx >= float(sliceLen)) rIdx = float(sliceLen - 1);
        const int off0 = int(rIdx);
        const int off1 = (off0 + 1 < sliceLen) ? (off0 + 1) : 0;
        const float frac = rIdx - float(off0);

        const int i0 = (sliceAnchor + off0) % maxFrames;
        const int i1 = (sliceAnchor + off1) % maxFrames;
        float sample = buf[i0] + frac * (buf[i1] - buf[i0]);

        // 20-sample micro-taper at loop boundaries so high-speed slices punch without nasty DC pops
        constexpr float kEdge = 20.0f;
        if (rIdx < kEdge) {
            sample *= (rIdx / kEdge);
        } else if (float(sliceLen) - rIdx < kEdge) {
            sample *= ((float(sliceLen) - rIdx) / kEdge);
        }

        // Exact Fracture speed modulation (line 479): step = baseRatio + ratioMod * lfo1 * baseRatio
        float step = baseRatio + ratioModDepth * lfo1 * baseRatio;
        if (std::fabs(step) < 0.12f) {
            step = (step < 0.0f) ? -0.12f : 0.12f;
        }
        step = std::max(-3.5f, std::min(3.5f, step));
        readPos += step;

        bool wrapped = false;
        if (readPos >= float(sliceLen)) {
            repeatCount += 1;
            readPos = 0.0f;
            wrapped = true;
        } else if (readPos < 0.0f) {
            repeatCount += 1;
            readPos = float(sliceLen - 1);
            wrapped = true;
        }

        if (wrapped && !freeze && repeatCount >= targetRepeats) {
            captureSlice(loopSamples, baseRatio);
        }

        return sample;
    }
};

// Direct port of fracture::Delay::processSample (0x00036344)
// Includes Fracture's exact 600 ms (0.6 * sampleRate = 28,800 samples) delay-time inertia glide!
struct FractureDelay {
    float* buf = nullptr;
    int maxFrames = 0;
    int writeIdx = 0;
    float currentMs = 220.0f;
    float targetMs = 220.0f;
    float stepMs = 0.0f;
    int smoothRemaining = 0;

    void init(float* memory, int frames) {
        buf = memory;
        maxFrames = frames;
        reset();
    }

    void reset() {
        if (buf && maxFrames > 0) {
            std::memset(buf, 0, size_t(maxFrames) * sizeof(float));
        }
        writeIdx = 0;
        currentMs = targetMs = 220.0f;
        stepMs = 0.0f;
        smoothRemaining = 0;
    }

    float processSample(float input, float delayMs, float feedback, float mix,
                        float lfo3, float delayModDepth, float sr) {
        if (!buf || maxFrames < 64) return input;

        // Exact Fracture 600 ms (0.6 * sr) delay ramp (prepareToPlay 0x23058: 0x3fe3333333333333 = 0.6)
        if (std::fabs(delayMs - targetMs) > 0.05f) {
            const int glideSamples = std::max(1, int(sr * 0.6f));
            targetMs = delayMs;
            smoothRemaining = glideSamples;
            stepMs = (targetMs - currentMs) / float(glideSamples);
        }
        if (smoothRemaining > 0) {
            smoothRemaining -= 1;
            currentMs = (smoothRemaining == 0) ? targetMs : (currentMs + stepMs);
        }

        // Exact Fracture Delay modulation (lines 278-280):
        // fVar7 = currentMs * 0.001 * sr; fVar7 = fVar7 + clamp(lfo3,-1,1) * delayModDepth * fVar7
        const float modClamped = std::max(-1.0f, std::min(1.0f, lfo3));
        float delaySamples = currentMs * 0.001f * sr;
        delaySamples += modClamped * delayModDepth * delaySamples;
        delaySamples = std::max(1.0f, std::min(float(maxFrames - 4), delaySamples));

        const int dInt = int(delaySamples);
        const float dFrac = delaySamples - float(dInt);

        int r0 = writeIdx + dInt;
        if (r0 >= maxFrames) r0 %= maxFrames;
        int r1 = r0 + 1;
        if (r1 >= maxFrames) r1 -= maxFrames;

        const float y0 = buf[r0];
        const float y1 = buf[r1];
        const float delayed = y0 + dFrac * (y1 - y0);

        // Fracture caps delay feedback at 0.96f (0x3f75c28f at 0x24580)
        const float fb = std::max(0.0f, std::min(0.96f, feedback * 0.96f));
        float writeVal = input + delayed * fb;
        if (std::fabs(writeVal) > 1.35f) {
            writeVal = fb::fastTanh(writeVal * 0.74f) * 1.35f;
        }
        buf[writeIdx] = writeVal;

        writeIdx -= 1;
        if (writeIdx < 0) writeIdx += maxFrames;

        // Fracture line 343: (delayed - input) * mix + input
        return input + (delayed - input) * fb::clamp(mix);
    }
};

struct Engine {
    float sr = 48000.0f;
    FractureStutter stutterL, stutterR;
    fb::FractureSVF svfL, svfR;
    FractureDelay delayL, delayR;
    FractureLFO lfo1L, lfo1R, lfo2L, lfo2R, lfo3L, lfo3R;
    bool prevReslice = false;

    // UI status readouts
    bool stutterActive = false;
    float currentLfo = 0.0f;
    float currentRatio = 1.0f;

    void init(float* memory, size_t totalFloats, float sampleRate = 48000.0f) {
        sr = sampleRate;
        if (memory && totalFloats >= kTotalFrames) {
            stutterL.init(memory, int(kStutterFrames));
            stutterR.init(memory + kStutterFrames, int(kStutterFrames));
            delayL.init(memory + kStutterFrames * 2, int(kDelayFrames));
            delayR.init(memory + kStutterFrames * 2 + kDelayFrames, int(kDelayFrames));
        }
        reset();
    }

    void reset() {
        stutterL.reset();
        stutterR.reset();
        svfL.reset();
        svfR.reset();
        delayL.reset();
        delayR.reset();
        lfo1L.reset(0x5DEECE66DULL, 0.0f);
        lfo1R.reset(0x9E3779B97ULL, 0.15f);
        lfo2L.reset(0xBF58476D1ULL, 0.25f);
        lfo2R.reset(0x94D049BB1ULL, 0.40f);
        lfo3L.reset(0x369DEA0F3ULL, 0.50f);
        lfo3R.reset(0xD1B54A32DULL, 0.65f);
        prevReslice = false;
        stutterActive = false;
        currentLfo = 0.0f;
        currentRatio = 1.0f;
    }

    // Exact Fracture applyModulationByLFO + direct un-attenuated 4x Leapfrog SVF
    float runFilter(fb::FractureSVF& svf, float x, float filterNorm01, float resKnob01,
                    int svfMode, float lfo2, float filterModDepth) {
        // Fracture applyModulationByLFO (0x25c7c): modulates in normalized 0..1 skew space!
        // modNorm = clamp01(norm + clamp(lfo2,-1,1) * modDepth * norm)
        const float modNorm = fb::clamp(filterNorm01 + std::max(-1.0f, std::min(1.0f, lfo2)) * filterModDepth * filterNorm01);
        const float cutoffHz = 20.0f * fb::fastPow2(modNorm * 9.5507468f); // 20 * 750^modNorm (20 Hz .. 15,000 Hz)

        // Fracture processBlock 0x24178: s10 = res01 * 1.6f (0x3fcccccd)
        const float res = fb::clamp(resKnob01) * 1.60f;

        // Pre-boost guitar level (1.75x) into the 4x leapfrog SVF so guitar peaks hit the exact
        // tanh() and x/sqrt(x^2+1) saturation window of Fracture without attenuating output!
        const float y = svf.process(x * 1.75f, cutoffHz, res, svfMode, sr);
        // Mode-dependent makeup so Bandpass, Highpass, Notch, and dark Lowpass all sit at full, punchy loudness
        const float makeup = (svfMode == 2) ? 1.85f : ((svfMode == 1) ? 1.55f : 1.22f);
        return y * makeup;
    }

    void processChannel(float in, bool isRight, const Params& p,
                        float baseSizeMs, float ratio, int repeats,
                        float filterNorm01, int svfMode, float baseDelayMs,
                        int chainOrder6,
                        float l1, float l2, float l3,
                        float sizeMod, float speedMod, float repMod,
                        float filterMod, float delayMod,
                        float& outWet) {
        auto& st = isRight ? stutterR : stutterL;
        auto& flt = isRight ? svfR : svfL;
        auto& dly = isRight ? delayR : delayL;

        const float dMs = isRight ? (baseDelayMs * 1.04f) : baseDelayMs;
        float s = in;

        auto doB = [&]() {
            s = st.processSample(s, baseSizeMs, ratio, repeats, l1, sizeMod, speedMod, repMod, p.freeze, sr);
        };
        auto doF = [&]() {
            s = runFilter(flt, s, filterNorm01, p.resonance, svfMode, l2, filterMod);
        };
        auto doD = [&]() {
            s = dly.processSample(s, dMs, p.delayFb, p.delayMix, l3, delayMod, sr);
        };

        // All 6 exact Fracture chain_order permutations (0x24354 cmp w8, #0x5)
        switch (chainOrder6) {
            case 0: doB(); doF(); doD(); break; // B -> F -> D
            case 1: doB(); doD(); doF(); break; // B -> D -> F
            case 2: doF(); doB(); doD(); break; // F -> B -> D
            case 3: doF(); doD(); doB(); break; // F -> D -> B
            case 4: doD(); doF(); doB(); break; // D -> F -> B
            default: doD(); doB(); doF(); break; // D -> B -> F
        }
        outWet = s;
    }

    void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        const float dryL = fb::safe(inL);
        const float dryR = fb::safe(inR);

        if (p.reslice && !prevReslice) {
            stutterL.triggerReslice();
            stutterR.triggerReslice();
        }
        prevReslice = p.reslice;

        // 1. Core Parameter Mappings matching Glitchmachines Fracture ranges
        constexpr float kLog2_640 = 9.32192809f;
        const float baseSizeMs = 1.5f * fb::fastPow2(fb::clamp(p.size) * kLog2_640); // 1.5 ms .. 960 ms
        const float ratio = mapStutterRatio(p.speed);
        const float repClamped = fb::clamp(p.repeats);
        const int repeats = (p.repeats < 0.02f) ? 0 : (1 + int(repClamped * std::sqrt(repClamped) * 99.0f));
        const float filterNorm01 = fb::clamp(p.filter);
        const float baseDelayMs = 2.0f + fb::fastPow(fb::clamp(p.delayTime), 1.6f) * 950.0f; // 2 ms .. 952 ms

        // 2. Three Independent LFO Rates (0.05 Hz .. 32 Hz)
        const float lfo1Hz = 0.05f * fb::fastPow2(fb::clamp(p.lfo1Rate) * kLog2_640);
        const float lfo2Hz = 0.05f * fb::fastPow2(fb::clamp(p.lfo2Rate) * kLog2_640);
        const float lfo3Hz = 0.05f * fb::fastPow2(fb::clamp(p.lfo3Rate) * kLog2_640);

        // 3. LFO Waveform Mapping (including Wave 5 = S&H and Wave 6 = Full-Cycle Interpolated Random Drift!)
        const int w1 = (p.lfo12Wave == 0) ? 6 : (p.lfo12Wave == 1 ? 0 : 5); // 6=Drift, 0=Sine, 5=Stepped S&H
        const int w2 = (p.lfo12Wave == 0) ? 6 : (p.lfo12Wave == 1 ? 1 : 3); // 6=Drift, 1=Tri,  3=Saw Down
        const int w3 = (p.lfo3AndBank == 0) ? 6 : (p.lfo3AndBank == 1 ? 0 : 5);

        const float l1L = lfo1L.process(lfo1Hz, w1, sr);
        const float l1R = lfo1R.process(lfo1Hz * 1.02f, w1, sr);
        const float l2L = lfo2L.process(lfo2Hz, w2, sr);
        const float l2R = lfo2R.process(lfo2Hz * 1.02f, w2, sr);
        const float l3L = lfo3L.process(lfo3Hz, w3, sr);
        const float l3R = lfo3R.process(lfo3Hz * 1.02f, w3, sr);

        // 4. Five Independent Bipolar Modulation Depths (-1.0 .. +1.0)
        const float sizeMod   = bipolarDepth(p.sizeMod);
        const float speedMod  = bipolarDepth(p.speedMod);
        const float repMod    = bipolarDepth(p.repMod);
        const float filterMod = bipolarDepth(p.filterMod);
        const float delayMod  = bipolarDepth(p.delayMod);

        // 5. Filter Mode & All 6 Chain Orders
        // filterType: 0 = LP (0), 1 = BP (2), 2 = HP (1) or Notch (3)
        int svfMode = 0;
        if (p.filterType == 0) svfMode = 0;
        else if (p.filterType == 1) svfMode = 2;
        else svfMode = (p.lfo3AndBank == 2) ? 3 : 1;

        const int orderBankOffset = (p.lfo3AndBank == 1) ? 3 : 0;
        const int chainOrder6 = std::max(0, std::min(5, p.orderSelect + orderBankOffset));

        float wetL = dryL, wetR = dryR;
        processChannel(dryL, false, p, baseSizeMs, ratio, repeats, filterNorm01, svfMode, baseDelayMs,
                       chainOrder6, l1L, l2L, l3L, sizeMod, speedMod, repMod, filterMod, delayMod, wetL);
        processChannel(dryR, true, p, baseSizeMs, ratio, repeats, filterNorm01, svfMode, baseDelayMs,
                       chainOrder6, l1R, l2R, l3R, sizeMod, speedMod, repMod, filterMod, delayMod, wetR);

        // 6. Output Level & Soft-Clipped Headroom Guard
        // At p.level = 0.50 (noon), gain is +6.5 dB (2.11x) so wet signal is always full, warm, and loud!
        // Full range: -2.5 dB (at 0.0) to +15.5 dB (at 1.0)
        const float dB = -2.5f + fb::clamp(p.level) * 18.0f;
        const float levelGain = fb::fastDbToLin(dB);
        wetL *= levelGain;
        wetR *= levelGain;

        // Smooth analog ceiling so hot resonant peaks never hard-clip
        if (std::fabs(wetL) > 0.75f) wetL = fb::fastTanh(wetL * 0.9f) / 0.9f;
        if (std::fabs(wetR) > 0.75f) wetR = fb::fastTanh(wetR * 0.9f) / 0.9f;

        const float mix = fb::clamp(p.mix);
        outL = fb::safe(dryL + (wetL - dryL) * mix);
        outR = fb::safe(dryR + (wetR - dryR) * mix);

        stutterActive = p.freeze || (repeats > 0 && stutterL.capturedEnergy >= 0.006f);
        currentLfo = l2L;
        currentRatio = ratio;
    }
};

} // namespace hhcutsequence
