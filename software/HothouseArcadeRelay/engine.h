#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "../shared/control-input.h"

namespace hharcaderelay {

constexpr size_t kStutterFrames = 48000; // 1.0 s stereo at 48 kHz
constexpr size_t kPitchBufSize = 4096;   // power-of-2 stereo pitch-shift delay

struct Params {
    float sampleRate = 0.0f;   // 0 = 48 kHz clean, 1 = 48 Hz extreme aliasing
    float bits = 0.0f;         // 0 = 24-bit clean, 1 = 1-bit comparator fuzz
    float mix = 0.75f;         // 0 = dry, 1 = wet (standardized Main Knob 3)
    float filter = 0.85f;      // 0 = 96 Hz dark, 1 = 22 kHz wide open
    float stutter = 0.0f;      // 0 = off; 3 speed ranges + random at max
    float seqRate = 0.0f;      // 0 = off; >0.04 = tempo-synced step multiplier
    float pattern = 0.0f;      // 10 curated 6-step patterns
    float seqDepth = 0.65f;    // modulation depth for Pitch / Filter / Sample Rate
    float resonance = 0.25f;   // Moog-style ladder resonance
    float drive = 0.20f;       // JFET input saturation
    float tempoBpm = 120.0f;   // 45..220 BPM (knob or tap tempo)
    float level = 0.50f;       // output makeup gain (unity at 0.5)
    int seqType = 0;           // 0 = Pitch, 1 = Filter, 2 = Sample Rate
    int playMode = 0;          // 0 = Continuous, 1 = Triggered, 2 = Random
    int filterMode = 0;        // 0 = Ladder LP, 1 = Bandpass, 2 = Env Ladder LP
    int stereoMode = 0;        // 0 = Wide, 1 = Ping-Pong, 2 = Mono
    bool freeze = false;       // Right footswitch hold freezes stutter buffer
};

// 10 curated 6-step musical patterns.
// Values in [0.0, 1.0]: 0.5 = neutral/root; <0.5 = down; >0.5 = up.
// Special tokens: -1.0f = SKIP step, -2.0f = MUTE step (Ottobit Jr. style).
inline constexpr int kPatternCount = 10;
inline constexpr float kPatterns[kPatternCount][6] = {
    // 0: Up Arp (root, +3, +5, +7, +10, +12)
    {0.500f, 0.625f, 0.708f, 0.792f, 0.917f, 1.000f},
    // 1: Down Cascade (+12, +7, +5, +3, 0, -5)
    {1.000f, 0.792f, 0.708f, 0.625f, 0.500f, 0.292f},
    // 2: Octave Hop (0, +12, 0, -12, +7, +12)
    {0.500f, 1.000f, 0.500f, 0.000f, 0.792f, 1.000f},
    // 3: Fifths Climb (0, +7, +12, +7, 0, -5)
    {0.500f, 0.792f, 1.000f, 0.792f, 0.500f, 0.292f},
    // 4: Acid Pulse (low-high-mid-peak-low-mid)
    {0.18f, 0.86f, 0.42f, 1.00f, 0.24f, 0.68f},
    // 5: Arcade Lead (0, +4, +7, +12, +7, +4)
    {0.500f, 0.667f, 0.792f, 1.000f, 0.792f, 0.667f},
    // 6: Synco Skip (5-step polyrhythm: step 5 is SKIPPED)
    {0.500f, 0.792f, 0.292f, 1.000f, -1.0f, 0.625f},
    // 7: Gate Chop (rhythmic MUTE steps for percussive glitch)
    {0.85f, -2.0f, 0.60f, 1.00f, -2.0f, 0.35f},
    // 8: Pendulum (0, +5, +10, +12, +10, +5)
    {0.500f, 0.708f, 0.917f, 1.000f, 0.917f, 0.708f},
    // 9: Chaos Bits (wide angular jumps)
    {1.000f, 0.083f, 0.792f, 0.208f, 0.958f, 0.000f},
};

// Musical pitch quantization (semitones from -12 to +12)
inline float quantizeSemitone(float rawSt) {
    return std::round(std::max(-12.0f, std::min(12.0f, rawSt)));
}

struct LadderFilter {
    float s[4]{};
    float process(float x, float cutoffHz, float res, float sr, bool bandpass) {
        const float fc = std::max(60.0f, std::min(sr * 0.44f, cutoffHz));
        const float g = tanf(3.14159265f * fc / sr);
        const float a = g / (1.0f + g);
        const float k = std::max(0.0f, std::min(3.55f, res * 3.55f));
        // Feedback with soft saturation to prevent runaway oscillation
        const float fb = tanhf(s[3] * 1.15f);
        float u = tanhf(x - k * fb);
        for (int i = 0; i < 4; ++i) {
            const float v = (u - s[i]) * a;
            const float y = v + s[i];
            s[i] = y + v;
            u = tanhf(y);
        }
        if (bandpass) {
            // 12 dB/oct resonant bandpass tap from 2nd minus 4th stage
            return (s[1] - s[3]) * 2.2f;
        }
        return s[3];
    }
    void reset() {
        s[0] = s[1] = s[2] = s[3] = 0.0f;
    }
};

struct StereoPitchShifter {
    float bufL[kPitchBufSize]{};
    float bufR[kPitchBufSize]{};
    uint32_t writePos = 0;
    float phase = 0.0f;

    void reset() {
        std::memset(bufL, 0, sizeof(bufL));
        std::memset(bufR, 0, sizeof(bufR));
        writePos = 0;
        phase = 0.0f;
    }

    static float readFrac(const float* buf, float idx) {
        constexpr float kSize = float(kPitchBufSize);
        while (idx < 0.0f) idx += kSize;
        while (idx >= kSize) idx -= kSize;
        const uint32_t i0 = uint32_t(idx) & (kPitchBufSize - 1);
        const uint32_t i1 = (i0 + 1) & (kPitchBufSize - 1);
        const float frac = idx - std::floor(idx);
        return buf[i0] + (buf[i1] - buf[i0]) * frac;
    }

    void process(float inL, float inR, float semitones, float& outL, float& outR) {
        bufL[writePos] = inL;
        bufR[writePos] = inR;

        if (std::fabs(semitones) < 0.05f) {
            outL = inL;
            outR = inR;
            writePos = (writePos + 1) & (kPitchBufSize - 1);
            return;
        }

        constexpr float kWin = 1600.0f; // ~33 ms window: tight tracking, low warble
        const float ratio = exp2f(semitones * (1.0f / 12.0f));
        const float delta = (1.0f - ratio) / kWin;
        phase += delta;
        phase -= floorf(phase);

        const float p0 = phase;
        const float p1 = p0 + 0.5f - floorf(p0 + 0.5f);

        // Hann windows summing to 1.0
        const float w0 = 0.5f - 0.5f * cosf(6.2831853f * p0);
        const float w1 = 0.5f - 0.5f * cosf(6.2831853f * p1);

        const float idx0 = float(writePos) - p0 * kWin - 4.0f;
        const float idx1 = float(writePos) - p1 * kWin - 4.0f;

        outL = readFrac(bufL, idx0) * w0 + readFrac(bufL, idx1) * w1;
        outR = readFrac(bufR, idx0) * w0 + readFrac(bufR, idx1) * w1;

        writePos = (writePos + 1) & (kPitchBufSize - 1);
    }
};

struct Engine {
    float sr = 48000.0f;
    float* stutterL = nullptr;
    float* stutterR = nullptr;
    size_t stutterFrames = 0;

    // Envelope & trigger state
    float envFast = 0.0f;
    float envSlow = 0.0f;
    float triggerCooldown = 0.0f;

    // Stutter state
    size_t stutterWrite = 0;
    bool stutterActive = false;
    bool stutterFrozen = false;
    float stutterReadPos = 0.0f;
    float stutterSliceLen = 6000.0f;
    float stutterSpeed = 1.0f;
    int stutterRepeatsLeft = 0;
    size_t stutterAnchor = 0;

    // Sequencer state
    float seqPhase = 0.0f;
    int seqStep = 0;
    int seqStepsRemaining = 0; // used in Triggered mode
    bool seqRunning = true;
    float currentStepVal = 0.5f;
    bool currentStepMuted = false;
    float muteGain = 1.0f;
    float smoothPitchSt = 0.0f;
    float smoothFilterMod = 0.0f;
    float smoothSrMod = 0.0f;

    // Sample-rate reducer & bitcrusher state
    float srPhaseL = 0.0f, srPhaseR = 0.0f;
    float holdL = 0.0f, holdR = 0.0f;

    // Filters & pitch shifter
    LadderFilter filterL, filterR;
    StereoPitchShifter pitchShifter;

    // Deterministic xorshift RNG
    uint32_t rngState = 0x51A7BEEFu;

    // Status readouts for browser UI
    int activeStep = 0;
    bool stutterNow = false;

    uint32_t nextRand() {
        uint32_t x = rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rngState = x ? x : 0xA341316Cu;
        return rngState;
    }

    float rand01() {
        return float(nextRand() & 0x00FFFFFFu) / 16777216.0f;
    }

    void init(float* bufL, float* bufR, size_t frames, float sampleRate = 48000.0f) {
        sr = sampleRate;
        stutterL = bufL;
        stutterR = bufR;
        stutterFrames = frames;
        reset();
    }

    void reset() {
        if (stutterL && stutterFrames) std::memset(stutterL, 0, stutterFrames * sizeof(float));
        if (stutterR && stutterFrames) std::memset(stutterR, 0, stutterFrames * sizeof(float));
        envFast = envSlow = 0.0f;
        triggerCooldown = 0.0f;
        stutterWrite = 0;
        stutterActive = false;
        stutterFrozen = false;
        stutterReadPos = 0.0f;
        stutterSliceLen = 6000.0f;
        stutterSpeed = 1.0f;
        stutterRepeatsLeft = 0;
        stutterAnchor = 0;
        seqPhase = 0.0f;
        seqStep = 0;
        seqStepsRemaining = 0;
        seqRunning = true;
        currentStepVal = 0.5f;
        currentStepMuted = false;
        muteGain = 1.0f;
        smoothPitchSt = 0.0f;
        smoothFilterMod = 0.0f;
        smoothSrMod = 0.0f;
        srPhaseL = srPhaseR = 0.0f;
        holdL = holdR = 0.0f;
        filterL.reset();
        filterR.reset();
        pitchShifter.reset();
        rngState = 0x51A7BEEFu;
        activeStep = 0;
        stutterNow = false;
    }

    void triggerStutter(const Params& p, bool forcedFreeze) {
        if (!stutterL || stutterFrames < 1024) return;
        static constexpr float kDivs[7] = {2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f};
        const float beatSec = 60.0f / std::max(45.0f, std::min(220.0f, p.tempoBpm));
        const float barSamples = beatSec * 2.0f * sr; // half-bar base

        float div = 8.0f;
        float speed = 1.0f;
        int repeats = 4;

        if (forcedFreeze && p.stutter < 0.04f) {
            div = 8.0f;
            speed = 1.0f;
        } else if (p.stutter >= 0.94f) {
            // Random glitch mode
            div = kDivs[nextRand() % 7];
            const int sp = int(nextRand() % 4);
            speed = (sp == 0) ? 1.0f : (sp == 1 ? 2.0f : (sp == 2 ? 0.5f : -1.0f));
            repeats = 2 + int(nextRand() % 6);
        } else if (p.stutter >= 0.64f) {
            // Half speed
            const int idx = std::min(6, int(((p.stutter - 0.64f) / 0.30f) * 7.0f));
            div = kDivs[idx];
            speed = 0.5f;
            repeats = 3 + (idx / 2);
        } else if (p.stutter >= 0.34f) {
            // Double speed
            const int idx = std::min(6, int(((p.stutter - 0.34f) / 0.30f) * 7.0f));
            div = kDivs[idx];
            speed = 2.0f;
            repeats = 4 + idx;
        } else {
            // Full speed
            const int idx = std::min(6, int(((p.stutter - 0.04f) / 0.30f) * 7.0f));
            div = kDivs[idx];
            speed = 1.0f;
            repeats = 3 + (idx / 2);
        }

        const float slice = std::max(600.0f, std::min(float(stutterFrames - 256), barSamples / div));
        stutterSliceLen = slice;
        stutterSpeed = speed;
        stutterRepeatsLeft = repeats;
        // Anchor just behind write head so we capture the fresh transient
        const size_t back = std::min(stutterFrames - 16, size_t(slice));
        stutterAnchor = (stutterWrite + stutterFrames - back) % stutterFrames;
        stutterReadPos = (speed < 0.0f) ? (slice - 1.0f) : 0.0f;
        stutterActive = true;
    }

    void advanceSeqStep(const Params& p) {
        const int patIdx = std::max(0, std::min(kPatternCount - 1, int(p.pattern * float(kPatternCount - 0.001f))));
        const float* pat = kPatterns[patIdx];

        for (int tries = 0; tries < 6; ++tries) {
            if (p.playMode == 2) {
                seqStep = int(nextRand() % 6);
            } else {
                seqStep = (seqStep + 1) % 6;
            }
            const float v = pat[seqStep];
            if (v > -0.5f) {
                currentStepVal = v;
                currentStepMuted = false;
                break;
            } else if (v < -1.5f) {
                // MUTE step
                currentStepMuted = true;
                break;
            }
            // -1.0f = SKIP step: immediately loop to next step!
        }
        activeStep = seqStep;
    }

    void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        const float dryL = inL;
        const float dryR = inR;

        // 1. Envelope detector & transient trigger
        const float monoIn = 0.5f * (inL + inR);
        const float absIn = std::fabs(monoIn);
        envFast += (absIn - envFast) * (absIn > envFast ? 0.025f : 0.0012f);
        envSlow += (absIn - envSlow) * 0.00025f;
        if (triggerCooldown > 0.0f) triggerCooldown -= 1.0f / sr;

        const bool transient = (envFast > 0.028f) && (envFast > envSlow * 2.05f + 0.015f) && (triggerCooldown <= 0.0f);
        if (transient) {
            triggerCooldown = 0.14f;
            if (p.stutter >= 0.04f && !p.freeze) {
                triggerStutter(p, false);
            }
            if (p.seqRate >= 0.04f && p.playMode == 1) {
                // Triggered sequencer burst: play 12 steps (2 full 6-step cycles)
                seqStep = 5; // so advanceSeqStep lands on 0
                seqPhase = 0.0f;
                seqStepsRemaining = 12;
                seqRunning = true;
                advanceSeqStep(p);
            }
        }

        // Handle right-footswitch stutter freeze: always grab the freshest audio behind write head!
        if (p.freeze && !stutterFrozen) {
            stutterFrozen = true;
            triggerStutter(p, true);
        } else if (!p.freeze && stutterFrozen) {
            stutterFrozen = false;
            if (p.stutter < 0.04f) stutterActive = false;
        }

        // 2. Stutter / Glitch Buffer
        float sigL = inL;
        float sigR = inR;
        if (stutterL && stutterR && stutterFrames > 0) {
            if (!stutterFrozen) {
                stutterL[stutterWrite] = inL;
                stutterR[stutterWrite] = inR;
                stutterWrite = (stutterWrite + 1) % stutterFrames;
            }

            if (stutterActive) {
                float rIdx = float(stutterAnchor) + stutterReadPos;
                const float fLen = float(stutterFrames);
                while (rIdx < 0.0f) rIdx += fLen;
                while (rIdx >= fLen) rIdx -= fLen;
                const size_t i0 = size_t(rIdx) % stutterFrames;
                const size_t i1 = (i0 + 1) % stutterFrames;
                const float frac = rIdx - floorf(rIdx);
                float sL = stutterL[i0] + (stutterL[i1] - stutterL[i0]) * frac;
                float sR = stutterR[i0] + (stutterR[i1] - stutterR[i0]) * frac;

                // Smooth 96-sample (2 ms) edge window to prevent clicks at slice boundaries
                const float edge = std::min(96.0f, stutterSliceLen * 0.2f);
                float win = 1.0f;
                if (stutterReadPos < edge) win = stutterReadPos / edge;
                else if (stutterReadPos > stutterSliceLen - edge) win = (stutterSliceLen - stutterReadPos) / edge;
                win = fb::clamp(win);

                // Stereo ping-pong on alternate repeats if stereoMode == 1
                if (p.stereoMode == 1 && (stutterRepeatsLeft & 1)) {
                    std::swap(sL, sR);
                    sL *= 1.15f;
                    sR *= 0.65f;
                }

                sigL = sL * win;
                sigR = sR * win;

                stutterReadPos += stutterSpeed;
                bool wrapped = false;
                if (stutterSpeed >= 0.0f && stutterReadPos >= stutterSliceLen) {
                    stutterReadPos -= stutterSliceLen;
                    wrapped = true;
                } else if (stutterSpeed < 0.0f && stutterReadPos < 0.0f) {
                    stutterReadPos += stutterSliceLen;
                    wrapped = true;
                }

                if (wrapped && !stutterFrozen) {
                    if (p.stutter < 0.04f) {
                        stutterActive = false;
                    } else if (--stutterRepeatsLeft <= 0) {
                        if (p.stutter >= 0.94f && envFast > 0.015f) {
                            triggerStutter(p, false);
                        } else {
                            stutterActive = false;
                        }
                    }
                }
            }
        }
        stutterNow = stutterActive;

        // 3. 6-Step Sequencer clock & modulation targets
        const bool seqEnabled = (p.seqRate >= 0.04f);
        if (seqEnabled) {
            static constexpr float kMults[8] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};
            const int mIdx = std::min(7, int(((p.seqRate - 0.04f) / 0.96f) * 8.0f));
            const float stepHz = (std::max(45.0f, std::min(220.0f, p.tempoBpm)) / 60.0f) * kMults[mIdx];

            if (p.playMode != 1) {
                seqRunning = true;
            }
            if (seqRunning) {
                seqPhase += stepHz / sr;
                if (seqPhase >= 1.0f) {
                    seqPhase -= 1.0f;
                    if (p.playMode == 1) {
                        if (--seqStepsRemaining <= 0) {
                            seqRunning = false;
                            currentStepVal = 0.5f;
                            currentStepMuted = false;
                        } else {
                            advanceSeqStep(p);
                        }
                    } else {
                        advanceSeqStep(p);
                    }
                }
            }
        } else {
            seqRunning = false;
            currentStepVal = 0.5f;
            currentStepMuted = false;
        }

        const float centeredStep = (seqEnabled && seqRunning) ? (currentStepVal - 0.5f) * 2.0f * p.seqDepth : 0.0f;
        const float targetPitch = (p.seqType == 0) ? quantizeSemitone(centeredStep * 12.0f) : 0.0f;
        const float targetFilter = (p.seqType == 1) ? centeredStep : 0.0f;
        const float targetSr = (p.seqType == 2) ? centeredStep : 0.0f;

        // Fast snappy smoothing (~3 ms) so steps pop rhythmically without zipper clicks
        smoothPitchSt += (targetPitch - smoothPitchSt) * 0.012f;
        smoothFilterMod += (targetFilter - smoothFilterMod) * 0.008f;
        smoothSrMod += (targetSr - smoothSrMod) * 0.008f;
        const float targetMute = (seqEnabled && seqRunning && currentStepMuted) ? 0.0f : 1.0f;
        muteGain += (targetMute - muteGain) * 0.015f;

        // 4. Pitch Shifter (when Pitch Sequencer is active)
        if (std::fabs(smoothPitchSt) > 0.05f) {
            pitchShifter.process(sigL, sigR, smoothPitchSt, sigL, sigR);
        } else {
            // Keep delay line warm so engaging pitch never clicks
            pitchShifter.process(sigL, sigR, 0.0f, sigL, sigR);
        }

        // 5. JFET Input Saturation / Drive
        const float preGain = 1.0f + p.drive * 4.5f;
        const float normDrive = 1.0f / tanhf(1.0f + p.drive * 1.4f);
        sigL = tanhf(sigL * preGain) * normDrive;
        sigR = tanhf(sigR * preGain) * normDrive;

        // 6. Sample-Rate Reducer (48 kHz down to 48 Hz)
        const float srAmt = fb::clamp(p.sampleRate + smoothSrMod * 0.48f);
        // 48000 * (48/48000)^srAmt = 48000 * 2^(-9.965784f * srAmt)
        const float targetRate = 48000.0f * exp2f(-9.965784f * srAmt);
        const float incL = std::min(1.0f, targetRate / sr);
        const float incR = (p.stereoMode == 0) ? std::min(1.0f, (targetRate * 0.965f) / sr) : incL;

        if (srAmt > 0.01f) {
            srPhaseL += incL;
            if (srPhaseL >= 1.0f) {
                srPhaseL -= floorf(srPhaseL);
                holdL = sigL;
            }
            srPhaseR += incR;
            if (srPhaseR >= 1.0f) {
                srPhaseR -= floorf(srPhaseR);
                holdR = sigR;
            }
            sigL = holdL;
            sigR = holdR;
        } else {
            holdL = sigL;
            holdR = sigR;
        }

        // 7. Bitcrusher (24-bit down to 1-bit with soft noise gate at extreme 1-bit)
        if (p.bits > 0.015f) {
            // 24 * (1/24)^bits = 24 * 2^(-4.5849625f * bits)
            const float bitDepth = 24.0f * exp2f(-4.5849625f * p.bits);
            const float steps = std::max(1.0f, exp2f(bitDepth - 1.0f));
            // Gentle noise gate only when bitDepth < 3.5 so silence doesn't buzz
            const float gate = (bitDepth < 3.5f) ? fb::clamp((envFast - 0.004f) * 45.0f) : 1.0f;
            auto crush = [steps, gate, bitDepth](float x) {
                if (bitDepth <= 1.25f) {
                    const float sq = (x >= 0.0f ? 0.55f : -0.55f) * gate;
                    const float q = roundf(x * steps) / steps;
                    const float blend = fb::clamp((1.25f - bitDepth) * 4.0f);
                    return q * (1.0f - blend) + sq * blend;
                }
                return roundf(x * steps) / steps;
            };
            sigL = crush(sigL);
            sigR = crush(sigR);
        }

        // 8. 4-Pole Moog-Style Resonant Ladder Filter
        float cutoffNorm = fb::clamp(p.filter + smoothFilterMod * 0.42f);
        if (p.filterMode == 2) {
            // Envelope-following auto-wah ladder LP
            cutoffNorm = fb::clamp(cutoffNorm * 0.55f + envFast * 2.2f);
        }
        // 96 * (22000/96)^cutoffNorm = 96 * 2^(7.840255f * cutoffNorm)
        const float cutoffHz = 96.0f * exp2f(7.840255f * cutoffNorm);
        const bool isBand = (p.filterMode == 1);
        sigL = filterL.process(sigL, cutoffHz, p.resonance, sr, isBand);
        sigR = filterR.process(sigR, cutoffHz, p.resonance, sr, isBand);

        // Apply sequencer mute gate & stereo mode
        sigL *= muteGain;
        sigR *= muteGain;
        if (p.stereoMode == 1 && seqEnabled && seqRunning) {
            const float pan = (seqStep & 1) ? 0.72f : 0.28f;
            sigL *= (1.35f - pan);
            sigR *= (0.65f + pan);
        } else if (p.stereoMode == 2) {
            const float m = 0.5f * (sigL + sigR);
            sigL = sigR = m;
        }

        // 9. Equal-power Dry/Wet Mix & Output Makeup Gain
        const float wetAmt = sinf(fb::clamp(p.mix) * 1.5707963f);
        const float dryAmt = cosf(fb::clamp(p.mix) * 1.5707963f);
        const float gain = 0.5f + fb::clamp(p.level);

        outL = fb::safe(tanhf((dryL * dryAmt + sigL * wetAmt) * gain));
        outR = fb::safe(tanhf((dryR * dryAmt + sigR * wetAmt) * gain));
    }
};

} // namespace hharcaderelay
