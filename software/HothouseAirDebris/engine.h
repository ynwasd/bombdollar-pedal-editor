#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include "controls.h"
#include "../shared/bounded-ring.h"
#include "../shared/clean-level.h"
#include "../shared/fast-math.h"

namespace airdebris {

struct DelayLine {
    float* data = nullptr;
    int size = 0, pos = 0;

    float* init(float* ptr, int count) {
        data = ptr;
        size = count;
        pos = 0;
        clear();
        return ptr + count;
    }

    void clear() {
        if (data && size > 0) std::memset(data, 0, sizeof(float) * size);
        pos = 0;
    }

    void push(float x) {
        if (!data || size <= 0) return;
        data[pos] = x;
        if (++pos >= size) pos = 0;
    }

    float read(float delaySamples) const {
        if (!data || size <= 2) return 0;
        delaySamples = fb::clamp(delaySamples, 1.f, float(size - 2));
        float idx = float(pos) - delaySamples;
        if (idx < 0) idx += float(size);
        if (idx >= float(size)) idx -= float(size);
        int a = int(idx);
        float frac = idx - a;
        int b = (a + 1 >= size) ? 0 : (a + 1);
        return data[a] + (data[b] - data[a]) * frac;
    }
};

struct OnePole {
    float y = 0;
    float low(float x, float c) {
        y += c * (x - y);
        return y;
    }
    float high(float x, float c) {
        y += c * (x - y);
        return x - y;
    }
};

inline float filterCoeff(float hz, float sr) {
    return fb::fastOnePoleHz(fb::clamp(hz, 15.f, sr * .45f), sr);
}

inline float softSat(float x) {
    const float a = std::fabs(x);
    return a <= .72f ? x : std::copysign(.72f + .26f * (a - .72f) / (.26f + a - .72f), x);
}

class EarlyDigitalReverb {
  public:
    static constexpr int numLines = 4;
    static constexpr int lineSize = 4096;
    static constexpr int diffSize = 1024;
    static constexpr int memorySize = numLines * lineSize + 4 * diffSize;

    float* init(float* ptr, float sampleRate) {
        sr = sampleRate;
        for (int i = 0; i < numLines; ++i) ptr = lines[i].init(ptr, lineSize);
        for (int i = 0; i < 4; ++i) ptr = diff[i].init(ptr, diffSize);
        reset();
        return ptr;
    }

    void reset() {
        for (auto& l : lines) l.clear();
        for (auto& d : diff) d.clear();
        for (auto& f : damp) f = OnePole{};
        for (auto& dc : dcBlock) dc = OnePole{};
        for (int i = 0; i < numLines; ++i) phase[i] = float(i) * .25f;
        revCtrlTick = 0;
        cachedFbGain = .6f; cachedDampC = .3f; cachedDcC = .0036f;
        cachedExciteScale = .35f; cachedOutNorm = .5f;
    }

    void process(float inL, float inR, float decayKnob, int type, float& outL, float& outR) {
        static constexpr float baseLengths[3][numLines] = {
            {1187.f, 1543.f, 2089.f, 2713.f}, // 0: Early Digital (synthetic metallic character)
            {1429.f, 1877.f, 2411.f, 3109.f}, // 1: Saturated Bloom (lush harmonic wash)
            {1789.f, 2311.f, 2999.f, 3821.f}  // 2: Dark Hall (deep warm space)
        };
        const int alg = fb::clamp(type, 0, 2);
        if ((revCtrlTick++ & 31) == 0) {
            const float d = fb::clamp(decayKnob);
            cachedFbGain = (d <= .92f)
                ? (.30f + .692f * (d > 1e-5f ? fb::fastPow2(.85f * fb::fastLog2(d / .92f)) : 0.f))
                : (.992f + .013f * ((d - .92f) / .08f));
            const float dampHz = (alg == 0) ? (4800.f + 7000.f * (1.f - .35f * d))
                               : (alg == 1) ? (2800.f + 5200.f * (1.f - .45f * d))
                                            : (1250.f + 2600.f * (1.f - .55f * d));
            cachedDampC = filterCoeff(dampHz, sr);
            cachedDcC = filterCoeff(28.f, sr);
            cachedExciteScale = (.42f - .20f * d * d) * ((alg == 1) ? .88f : 1.f);
            cachedOutNorm = .58f / (1.f + .45f * d * d);
            const float modDepth = (alg == 0) ? 4.5f : (alg == 1) ? 14.f : 9.f;
            const float modRate = (alg == 0) ? .35f : (alg == 1) ? .55f : .22f;
            for (int i = 0; i < numLines; ++i) {
                phase[i] += (modRate * (1.f + .17f * i) * 32.f) / sr;
                if (phase[i] >= 1.f) phase[i] -= 1.f;
                cachedDelay[i] = baseLengths[alg][i] + modDepth * fb::fastSinTurn(phase[i]);
            }
        }

        const float aL = allpass(0, allpass(1, inL, .62f), .62f);
        const float aR = allpass(2, allpass(3, inR, .62f), .62f);

        float r[numLines];
        float sum = 0;
        for (int i = 0; i < numLines; ++i) {
            float tap = lines[i].read(cachedDelay[i]);
            tap = damp[i].low(tap, cachedDampC);
            tap = dcBlock[i].high(tap, cachedDcC);
            r[i] = tap;
            sum += tap;
        }
        sum *= .5f; // 4x4 Householder reflection factor (2 / N)

        for (int i = 0; i < numLines; ++i) {
            const float excite = ((i & 1) ? aR : aL) * cachedExciteScale;
            float next = (r[i] - sum) * cachedFbGain + excite;
            if (alg == 0) next = softSat(next * 1.12f) * .88f;
            else if (alg == 1) next = softSat(next * 1.18f) * .835f;
            else next = softSat(next * 1.06f) * .92f;
            lines[i].push(fb::safe(next));
        }

        outL = (r[0] + r[2] - r[1] * .35f) * cachedOutNorm;
        outR = (r[1] + r[3] - r[0] * .35f) * cachedOutNorm;
    }

  private:
    float allpass(int idx, float x, float g) {
        static constexpr float apLen[4] = {173.f, 281.f, 197.f, 313.f};
        const float d = diff[idx].read(apLen[idx]);
        const float v = x + d * g;
        diff[idx].push(fb::safe(v));
        return d - v * g;
    }

    DelayLine lines[numLines], diff[4];
    OnePole damp[numLines], dcBlock[numLines];
    float sr = 48000.f;
    float phase[numLines]{}, cachedDelay[numLines]{1187.f, 1543.f, 2089.f, 2713.f};
    float cachedFbGain = .6f, cachedDampC = .3f, cachedDcC = .0036f;
    float cachedExciteScale = .35f, cachedOutNorm = .5f;
    int revCtrlTick = 0;
};

class Engine {
  public:
    static constexpr size_t bufferSamples = 786432; // >16.38 s per channel at 48 kHz
    static constexpr size_t driftSamples = 2048;
    static constexpr size_t memorySamples = bufferSamples * 2 + driftSamples * 2 + EarlyDigitalReverb::memorySize;

    void init(float* memory, float rate) {
        sampleRate = rate > 8000.f ? rate : 48000.f;
        float* ptr = memory;
        for (int ch = 0; ch < 2; ++ch) {
            history[ch].init(ptr, bufferSamples);
            ptr += bufferSamples;
        }
        for (int ch = 0; ch < 2; ++ch) {
            ptr = driftLine[ch].init(ptr, driftSamples);
        }
        ptr = reverb.init(ptr, sampleRate);
        reset();
    }

    void reset() {
        for (int ch = 0; ch < 2; ++ch) {
            if (history[ch].data && history[ch].size) {
                std::memset(history[ch].data, 0, sizeof(float) * history[ch].size);
            }
            history[ch].pos = 0;
            history[ch].valid = 0;
            driftLine[ch].clear();
            for (int st = 0; st < 4; ++st) {
                lpPole[ch][st] = 0;
                hpPole[ch][st] = 0;
            }
            for (int b = 0; b < 2; ++b) {
                bpLow[ch][b] = 0;
                bpBand[ch][b] = 0;
            }
            dcIn[ch] = dcOut[ch] = 0;
        }
        reverb.reset();
        for (auto& g : voices) g = Grain{};
        rng.state = 0x4d595df4u;
        spawnClock = 0;
        nextVoice = 0;
        controlTick = 0;
        inputEnvFast = inputEnvSlow = postEnv = 0;
        followSilenceSamples = 0;
        followAutoFrozen = false;
        noteEnv = 0;
        driftPhase1 = 0;
        driftPhase2 = .37f;
        driftWalk = 0;
        driftDelay = 48.f;
        failTimer = 0;
        failGain = 1.f;
        failTarget = 1.f;
        failDropSample = 0;
        wetGate = 1.f;
        mixSmooth = .54f;
        reverbSmooth = .36f;
        inputGainSmooth = 1.f;
    }

    bool isBufferFrozen() const { return bufferFrozen; }
    bool isFollowFrozen() const { return followAutoFrozen; }
    float activeLengthSeconds() const { return currentLengthSeconds; }
    int activeGrainCount() const {
        int c = 0;
        for (const auto& g : voices) if (g.active) ++c;
        return c;
    }

    void process(float inL, float inR, const Parameters& p, float* out) {
        if (controlTick == 0) {
            updateBlockParameters(p);
        }
        controlTick = (controlTick + 1) & 31;
        // 1. Input Gain (-24 dB at 0.0, 0 dB unity at 0.5, +3 dB at 1.0)
        inputGainSmooth += .002f * (cachedTargetInGain - inputGainSmooth);

        const float rawL = fb::safe(inL) * inputGainSmooth;
        const float rawR = fb::safe(inR) * inputGainSmooth;
        const float monoAbs = .5f * (std::fabs(rawL) + std::fabs(rawR));

        // Input envelope tracking for Mode 2 (Follow) and Mode 3 (Note)
        inputEnvFast += (monoAbs - inputEnvFast) * (monoAbs > inputEnvFast ? .06f : .0015f);
        inputEnvSlow += (monoAbs - inputEnvSlow) * .0004f;

        // 2. Mode-dependent buffer freezing & note envelope
        if (p.mode == 0) {
            // Mode 1: Freeze. Left/Alt footswitch freezes the sample buffer while grains continue to play.
            bufferFrozen = p.altFreeze;
            followAutoFrozen = false;
            noteEnv = 1.f;
        } else if (p.mode == 1) {
            // Mode 2: Follow. Listens and plays grains, freezing whenever it detects silence.
            // Alt footswitch disables auto-freeze when latched on.
            const bool autoFreezeEnabled = !p.altFreeze;
            const float silenceThreshold = .012f;
            if (inputEnvFast > silenceThreshold * 1.35f) {
                followSilenceSamples = 0;
                followAutoFrozen = false;
            } else if (inputEnvFast < silenceThreshold) {
                if (followSilenceSamples < int(sampleRate * 2)) ++followSilenceSamples;
                if (autoFreezeEnabled && followSilenceSamples > int(sampleRate * .065f)) {
                    followAutoFrozen = true;
                }
            }
            if (!autoFreezeEnabled) followAutoFrozen = false;
            bufferFrozen = followAutoFrozen;
            noteEnv = 1.f;
        } else {
            // Mode 3: Note. Alt footswitch freezes a 4-second sample.
            // When frozen, grains only sound when activated by input audio dynamics, with Length setting note decay.
            bufferFrozen = p.altFreeze;
            followAutoFrozen = false;
            const float lenClamped = fb::clamp(p.length);
            const float noteDecaySeconds = .08f + 3.92f * (lenClamped > 1e-5f ? fb::fastPow2(1.6f * fb::fastLog2(lenClamped)) : 0.f);
            const float releaseCoeff = 1.f / std::max(64.f, noteDecaySeconds * sampleRate);
            if (!bufferFrozen) {
                noteEnv = 1.f;
            } else {
                const float trigLevel = std::min(1.f, inputEnvFast * 6.5f);
                if (trigLevel > noteEnv) {
                    noteEnv += .04f * (trigLevel - noteEnv);
                } else {
                    noteEnv = std::max(0.f, noteEnv - releaseCoeff);
                }
            }
        }

        // Write incoming stereo signal into rolling circular buffer unless frozen or bypassed
        if (!bufferFrozen && p.engaged) {
            history[0].push(rawL);
            history[1].push(rawR);
        }

        // 3. Granular synthesis scheduler (8 polyphonic stereo voices)
        spawnClock += 1.f / std::max(64.f, currentIntervalSamples);
        if (spawnClock >= 1.f) {
            spawnClock -= 1.f;
            if (history[0].valid > 128 && (p.mode != 2 || !bufferFrozen || noteEnv > .01f)) {
                spawnGrain(p);
            }
        }

        float grainL = 0, grainR = 0, weightSum = 0;
        const float shapeKnob = fb::clamp(p.shape);
        for (auto& g : voices) {
            if (!g.active) continue;
            if (g.age >= g.duration) {
                g.active = false;
                continue;
            }
            const float phase = float(g.age) / float(std::max(1, g.duration));
            const float env = grainEnvelope(phase, shapeKnob) * g.volume;
            const float sL = history[0].at(g.readPos);
            const float sR = history[1].at(g.readPos);
            grainL += sL * env * g.panL;
            grainR += sR * env * g.panR;
            weightSum += env * .707f;
            g.readPos = fb::wrap(g.readPos + g.rate, float(history[0].size));
            ++g.age;
        }

        // Shape envelope energy compensation: sharp ramp envelopes have lower average window duty cycle than a bell curve
        const float shapeComp = 1.f + .26f * std::fabs(shapeKnob - .5f) * 2.f;
        const float norm = shapeComp / std::max(.65f, (.42f + .30f * weightSum));
        grainL *= norm * noteEnv * fb::cleanLevelGain(1.52f);
        grainR *= norm * noteEnv * fb::cleanLevelGain(1.52f);

        // DC block on grain sum
        for (int ch = 0; ch < 2; ++ch) {
            float& g = (ch == 0) ? grainL : grainR;
            const float y = g - dcIn[ch] + .995f * dcOut[ch];
            dcIn[ch] = g;
            dcOut[ch] = y;
            g = fb::safe(y);
        }

        // 4. Wet effect chain (Grains -> Reverb -> Pitch Drift -> Failure -> Filter)
        // True Master Mix: Mix blends between 100% untouched dry signal (at 0%) and the complete wet effect chain (at 100%).
        mixSmooth += .002f * (fb::clamp(p.mix) - mixSmooth);
        wetGate += .003f * ((p.engaged ? 1.f : 0.f) - wetGate);
        if (std::fabs(fb::clamp(p.mix) - mixSmooth) < 1e-4f) mixSmooth = fb::clamp(p.mix);
        if (std::fabs((p.engaged ? 1.f : 0.f) - wetGate) < 1e-4f) wetGate = p.engaged ? 1.f : 0.f;

        float wetL = grainL;
        float wetR = grainR;

        // 5. Post-Grain Stage 1: Early-Digital Reverb (with 3 selectable algorithms on Page 3 right toggle)
        reverbSmooth += .002f * (fb::clamp(p.reverb) - reverbSmooth);
        if (std::fabs(fb::clamp(p.reverb) - reverbSmooth) < 1e-4f) reverbSmooth = fb::clamp(p.reverb);
        float revL = 0, revR = 0;
        if (reverbSmooth > .001f || !p.engaged) {
            // Feed reverb from the wet granular signal (or input when grains are minimal) while engaged so trails decay when bypassed
            const float revInL = p.engaged ? (wetL + rawL * .25f) : 0.f;
            const float revInR = p.engaged ? (wetR + rawR * .25f) : 0.f;
            reverb.process(revInL, revInR, p.decay, p.reverbType, revL, revR);
            wetL = fb::mix(wetL, revL * 1.15f, reverbSmooth);
            wetR = fb::mix(wetR, revR * 1.15f, reverbSmooth);
        }

        // 6. Post-Grain Stage 2: Pitch Drift (slow wandering wow/flutter & unstable oscillator drift)
        const float driftKnob = fb::clamp(p.drift);
        driftLine[0].push(wetL);
        driftLine[1].push(wetR);
        if (driftKnob > .005f) {
            const float rate1 = (.18f + 1.6f * driftKnob * driftKnob) / sampleRate;
            const float rate2 = (.43f + 4.8f * driftKnob * driftKnob * driftKnob) / sampleRate;
            driftPhase1 += rate1;
            if (driftPhase1 >= 1.f) driftPhase1 -= 1.f;
            driftPhase2 += rate2;
            if (driftPhase2 >= 1.f) {
                driftPhase2 -= 1.f;
                driftWalk = fb::clamp(driftWalk + (rng.next() - .5f) * .65f, -1.f, 1.f);
            }
            const float mod = .62f * fb::fastSinTurn(driftPhase1)
                            + .25f * fb::fastSinTurn(driftPhase2)
                            + .13f * driftWalk;
            // Max modulation depth scales up to ~18 ms for seasick tape transport detuning
            const float depthSamples = (.0006f + .017f * driftKnob * driftKnob) * sampleRate;
            const float targetDelay = 24.f + depthSamples * (1.f + mod);
            driftDelay += .0015f * (targetDelay - driftDelay);
            wetL = driftLine[0].read(driftDelay);
            wetR = driftLine[1].read(driftDelay * (1.f + .035f * driftKnob));
        }

        // 7. Post-Grain Stage 3: Failure (threshold-dependent disintegration gate / flaking magnetic tape)
        const float failKnob = fb::clamp(p.failure);
        if (failKnob > .005f) {
            const float postAbs = .5f * (std::fabs(wetL) + std::fabs(wetR));
            postEnv += (postAbs - postEnv) * (postAbs > postEnv ? .04f : .0008f);
            // Logarithmic threshold curve: higher Failure demands louder signal to hold together
            const float threshold = .0065f * fb::fastPow2(5.087463f * failKnob); // 34^failKnob
            if (--failTimer <= 0) {
                // Segment duration between 6 ms and 55 ms for sputtering tape flake cadence
                failTimer = int(sampleRate * (.006f + .048f * rng.next() * (1.f - .55f * failKnob)));
                if (postEnv >= threshold) {
                    // Above threshold: mostly intact, rare micro-crackle at extreme failure
                    failTarget = (failKnob > .78f && rng.next() < (failKnob - .78f) * .45f) ? .38f : 1.f;
                } else {
                    // Below threshold: messy probability dropout and sputtering fragments
                    const float ratio = fb::clamp(postEnv / std::max(1e-5f, threshold), 0.f, 1.f);
                    const float surviveProb = ratio > 1e-5f ? fb::fastPow2((.52f + 1.25f * failKnob) * fb::fastLog2(ratio)) : 0.f;
                    const float roll = rng.next();
                    if (roll < surviveProb * .75f) {
                        failTarget = 1.f;
                    } else if (roll < surviveProb) {
                        failTarget = .22f + .45f * rng.next(); // sputtering partial contact
                    } else {
                        failTarget = 0.f; // full flake dropout
                    }
                }
            }
            failGain += (failTarget - failGain) * (failTarget < failGain ? .035f : .018f);
            // Compensate surviving fragments so sputtering signals keep musical presence instead of disappearing
            const float survivalMakeup = 1.f + .45f * failKnob;
            wetL *= failGain * survivalMakeup;
            wetR *= failGain * survivalMakeup;
        } else {
            failGain = 1.f;
        }

        // 8. Post-Grain Stage 4: Filter (DJ-style bipolar filter with 3 voices on Page 2 right toggle)
        const float filterKnob = fb::clamp(p.filter);
        if (std::fabs(filterKnob - .5f) > .01f) {
            applyFilter(wetL, wetR, filterKnob, p.filterType);
        }

        wetL = softSat(wetL);
        wetR = softSat(wetR);

        // 9. Master Equal-Power Dry / Wet Mix & Buffered Bypass Trails
        // Dry path is completely untouched by Grains, Reverb, Drift, Failure, or Filter.
        // At Mix = 0%, output is 100% pure dry guitar. At Mix = 100%, output is 100% total processed wet signal.
        // Equal-power sine/cosine curve avoids the -3 dB mid-knob volume dip.
        const float activeMix = mixSmooth * wetGate;
        const float dryGain = fb::fastCosTurn(activeMix * .25f);
        const float wetGain = fb::fastSinTurn(activeMix * .25f);
        const float trailL = revL * reverbSmooth * mixSmooth * (1.f - wetGate);
        const float trailR = revR * reverbSmooth * mixSmooth * (1.f - wetGate);
        out[0] = fb::safe(inL * dryGain + wetL * wetGain + trailL);
        out[1] = fb::safe(inR * dryGain + wetR * wetGain + trailR);
    }

  private:
    struct Grain {
        bool active = false;
        float readPos = 0;
        float rate = 1.f;
        int age = 0;
        int duration = 1000;
        float volume = 1.f;
        float panL = 1.f;
        float panR = 1.f;
    };

    fb::BoundedRing history[2];
    DelayLine driftLine[2];
    EarlyDigitalReverb reverb;
    Grain voices[6];
    fb::Random rng;
    float cachedTargetInGain = 1.f, cachedFiltC = 0.2f, cachedFiltMakeup = 1.f, cachedW1 = 0.05f, cachedW2 = 0.15f;

    float sampleRate = 48000.f;
    float currentLengthSeconds = 2.f;
    float currentLengthSamples = 96000.f;
    float currentIntervalSamples = 4800.f;
    float currentGrainSamples = 9600.f;
    float spawnClock = 0;
    int nextVoice = 0;
    int controlTick = 0;

    bool bufferFrozen = false;
    bool followAutoFrozen = false;
    int followSilenceSamples = 0;
    float inputEnvFast = 0, inputEnvSlow = 0, postEnv = 0;
    float noteEnv = 1.f;

    float driftPhase1 = 0, driftPhase2 = .37f, driftWalk = 0, driftDelay = 48.f;
    int failTimer = 0;
    float failGain = 1.f, failTarget = 1.f, failDropSample = 0;
    float lpPole[2][4]{}, hpPole[2][4]{};
    float bpLow[2][2]{}, bpBand[2][2]{};
    float dcIn[2]{}, dcOut[2]{};
    float wetGate = 1.f, mixSmooth = .54f, reverbSmooth = .36f, inputGainSmooth = 1.f;

    static float mapLengthSeconds(float k) {
        // Manual page 6: 150ms minimum to 16s maximum, middle of the knob (0.5) is 2 seconds.
        k = fb::clamp(k);
        if (k <= .5f) {
            return .15f * std::pow(2.f / .15f, k * 2.f);
        }
        return 2.f * std::pow(16.f / 2.f, (k - .5f) * 2.f);
    }

    void updateBlockParameters(const Parameters& p) {
        // In Mode 3 (Note), sample length is fixed at 4 seconds while Length sets note decay (Manual page 9)
        currentLengthSeconds = (p.mode == 2) ? 4.f : mapLengthSeconds(p.length);
        currentLengthSamples = fb::clamp(currentLengthSeconds * sampleRate, 7200.f, float(bufferSamples - 256));

        const float dens = fb::clamp(p.density);
        if (p.timing == 2) {
            // Tap Tempo Subdivision sync matching Manual page 6 MIDI clock table:
            // 1/4 rate (whole), 1/2 rate (half), 1x (quarter), 2x (8th), 4x (16th), 8x (32nd)
            static constexpr float mults[6] = {4.f, 2.f, 1.f, .5f, .25f, .125f};
            const int idx = fb::clamp(int(dens * 5.99f), 0, 5);
            const float beatSec = fb::clamp(p.tapIntervalSeconds, .15f, 1.8f);
            currentIntervalSamples = fb::clamp(beatSec * mults[idx] * sampleRate,
                                               .010f * sampleRate, .800f * sampleRate);
        } else {
            // Manual page 6: Density ranges from 700ms to 10ms apart, scaled interactively with Length
            const float lengthScale = fb::clamp(.45f + .55f * (currentLengthSeconds / 2.f), .35f, 1.35f);
            float baseInterval = .700f * std::pow(.010f / .700f, dens) * lengthScale;
            if (p.timing == 1) {
                // Dotted timing extension: 1.5x rhythmic dotted grain spacing
                baseInterval *= 1.5f;
            }
            currentIntervalSamples = fb::clamp(baseInterval * sampleRate, .008f * sampleRate, .950f * sampleRate);
        }

        // Manual page 6: Size from 10ms up to 2 seconds, capped by current sample Length
        const float sizeKnob = fb::clamp(p.size);
        const float maxGrainSec = std::min(2.f, currentLengthSeconds * .92f);
        const float grainSec = .010f * std::pow(std::max(1.1f, maxGrainSec / .010f), sizeKnob);
        currentGrainSamples = fb::clamp(grainSec * sampleRate, .010f * sampleRate, currentLengthSamples * .92f);

        const float inKnob = fb::clamp(p.input);
        const float inDb = (inKnob <= .5f) ? (-24.f * (1.f - inKnob * 2.f)) : (3.f * (inKnob - .5f) * 2.f);
        cachedTargetInGain = fb::fastDbToLin(inDb);

        const float fk = fb::clamp(p.filter);
        const int fmode = fb::clamp(p.filterType, 0, 2);
        if (fmode == 2) {
            const float f1 = 280.f + 620.f * fk;
            const float f2 = 850.f + 1750.f * fk * fk;
            cachedW1 = 2.f * fb::fastSinTurn(.5f * std::min(f1, sampleRate * .24f) / sampleRate);
            cachedW2 = 2.f * fb::fastSinTurn(.5f * std::min(f2, sampleRate * .24f) / sampleRate);
        } else if (fk < .49f) {
            const float norm = fb::clamp(fk / .49f, 0.f, 1.f);
            cachedFiltC = filterCoeff(40.f * fb::fastPow2(8.965784f * norm), sampleRate);
            cachedFiltMakeup = 1.f + .38f * fb::fastSinTurn(norm * .5f);
        } else if (fk > .51f) {
            const float norm = fb::clamp((fk - .51f) / .49f, 0.f, 1.f);
            cachedFiltC = filterCoeff(40.f * fb::fastPow2(8.228819f * norm), sampleRate);
            cachedFiltMakeup = 1.f + .45f * fb::fastSinTurn(norm * .5f);
        }
    }

    static float grainEnvelope(float phase, float shapeKnob) {
        phase = fb::clamp(phase, 0.f, 1.f);
        // Smooth parabolic bell (zero trig per grain!)
        const float bell = 4.f * phase * (1.f - phase);
        // Ramp down (sharp attack, smooth decay)
        const float attackDown = std::min(1.f, phase * 18.f);
        const float rampDown = attackDown * (1.f - phase) * (1.f - phase);
        // Ramp up (smooth reverse-swell attack, quick tail)
        const float releaseUp = std::min(1.f, (1.f - phase) * 18.f);
        const float rampUp = phase * phase * releaseUp;

        if (shapeKnob <= .5f) {
            return fb::mix(rampDown, bell, shapeKnob * 2.f);
        }
        return fb::mix(bell, rampUp, (shapeKnob - .5f) * 2.f);
    }

    float pickOctaveSemitones(float octaveKnob) {
        // Manual page 7 & 12:
        // Minimum (0.0) = 100% -1 octave (-12 st)
        // Center (0.5)  = 0 octaves (0 st)
        // 3 o'clock (0.75) = 100% +1 octave (+12 st)
        // Maximum (1.0) = 100% +2 octaves (+24 st), with probability blending in between
        const float k = fb::clamp(octaveKnob);
        const float r = rng.next();
        if (k < .46f) {
            const float probDown = (.46f - k) / .46f;
            return (r < probDown) ? -12.f : 0.f;
        }
        if (k <= .54f) {
            return 0.f;
        }
        if (k <= .75f) {
            const float probUp1 = (k - .54f) / (.75f - .54f);
            return (r < probUp1) ? 12.f : 0.f;
        }
        const float probUp2 = (k - .75f) / .25f;
        return (r < probUp2) ? 24.f : 12.f;
    }

    static float pickShiftSemitones(float shiftKnob) {
        // Manual page 8 & 13: Stepped semitones from -12 to +12, center is 0
        const float k = fb::clamp(shiftKnob);
        if (k >= .455f && k <= .545f) return 0.f;
        return std::round((k * 2.f - 1.f) * 12.f);
    }

    void spawnGrain(const Parameters& p) {
        Grain& g = voices[nextVoice];
        nextVoice = (nextVoice + 1) % 6;

        // Stability (Manual page 8): Maximum (1.0) is fully stable; minimum (0.0) randomizes size, volume, and density
        const float instability = 1.f - fb::clamp(p.stability);
        const float sizeJitter = 1.f + instability * (rng.next() * 1.4f - .55f);
        const float volJitter = 1.f - instability * .68f * rng.next();
        const float intervalJitter = 1.f + instability * (rng.next() * 1.2f - .6f);
        spawnClock = fb::clamp(spawnClock + (1.f - intervalJitter) * .35f, -.5f, .95f);

        // Pitch = Octave probability + stepped Shift semitones
        const float semitones = pickOctaveSemitones(p.octave) + pickShiftSemitones(p.shift);
        const float rate = fb::clamp(std::pow(2.f, semitones / 12.f), .25f, 4.f);

        // Direction (Manual page 8): probability of playing in reverse from 0 to 100%
        const bool reverse = rng.next() < fb::clamp(p.direction);

        const float avail = float(std::min<size_t>(history[0].valid, size_t(currentLengthSamples)));
        const float durSamples = fb::clamp(currentGrainSamples * sizeJitter, 240.f, std::max(360.f, avail * .85f / rate));
        const float travel = durSamples * rate;

        // Position (Manual page 7): Min (0.0) = Oldest in sample length, Max (1.0) = Newest
        // Scatter adds randomization to the position of each grain relative to Position
        const float posKnob = fb::clamp(p.position);
        const float scatterSpan = fb::clamp(p.scatter) * (rng.next() * 2.f - 1.f) * .5f;
        const float normalizedBack = fb::clamp((1.f - posKnob) + scatterSpan, 0.f, 1.f);
        const float minBack = travel + 16.f;
        const float maxBack = std::max(minBack + 8.f, avail - 16.f);
        const float delayBack = minBack + normalizedBack * (maxBack - minBack);

        const float startPos = fb::wrap(float(history[0].pos) - delayBack, float(history[0].size));
        g.readPos = fb::wrap(startPos + (reverse ? travel : 0.f), float(history[0].size));
        g.rate = reverse ? -rate : rate;
        g.duration = std::max(128, int(durSamples));
        g.age = 0;
        g.volume = fb::clamp(volJitter, .2f, 1.f);

        // Width (Manual page 8): stereo field range grains are placed on at random (Min=mono, Max=full stereo)
        const float pan = (rng.next() * 2.f - 1.f) * fb::clamp(p.width);
        const float angle = (pan + 1.f) * .25f * fb::pi;
        g.panL = std::cos(angle) * 1.414f;
        g.panR = std::sin(angle) * 1.414f;
        g.active = true;
    }

    void applyFilter(float& l, float& r, float filterKnob, int filterType) {
        // Manual page 10 & 13:
        // At center (0.5) fully open.
        // Counter-clockwise (<0.5): cuts highs from 20kHz down to 40Hz.
        // Clockwise (>0.5): cuts lows from 40Hz up to 20kHz.
        const int mode = fb::clamp(filterType, 0, 2);
        float ch[2] = {l, r};

        if (mode == 2) {
            const float w1 = cachedW1, w2 = cachedW2;
            const float q = .24f;
            const float blend = std::min(1.f, std::fabs(filterKnob - .5f) * 2.4f);
            for (int c = 0; c < 2; ++c) {
                float x = ch[c];
                bpLow[c][0] += w1 * bpBand[c][0];
                float hp1 = x - bpLow[c][0] - q * bpBand[c][0];
                bpBand[c][0] += w1 * hp1;

                bpLow[c][1] += w2 * bpBand[c][1];
                float hp2 = x - bpLow[c][1] - q * bpBand[c][1];
                bpBand[c][1] += w2 * hp2;

                const float vowel = (bpBand[c][0] * .55f + bpBand[c][1] * .45f) * .95f;
                ch[c] = fb::mix(x, vowel, blend);
            }
            l = ch[0];
            r = ch[1];
            return;
        }

        const float c = cachedFiltC;
        if (filterKnob < .49f) {
            const int stages = (mode == 1) ? 4 : 2;
            const float lpMakeup = cachedFiltMakeup;
            for (int i = 0; i < 2; ++i) {
                float x = ch[i];
                if (mode == 1) x -= .32f * lpPole[i][3];
                for (int s = 0; s < stages; ++s) {
                    lpPole[i][s] += c * (x - lpPole[i][s]);
                    x = lpPole[i][s];
                }
                ch[i] = x * lpMakeup;
            }
        } else {
            const int stages = (mode == 1) ? 2 : 1;
            const float hpMakeup = cachedFiltMakeup;
            for (int i = 0; i < 2; ++i) {
                float x = ch[i];
                for (int s = 0; s < stages; ++s) {
                    hpPole[i][s] += c * (x - hpPole[i][s]);
                    x = x - hpPole[i][s];
                }
                ch[i] = x * hpMakeup;
            }
        }
        l = ch[0];
        r = ch[1];
    }
};

} // namespace airdebris
