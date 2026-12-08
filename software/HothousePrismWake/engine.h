#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "../shared/bounded-ring.h"
#include "../shared/clean-level.h"

namespace hhprismwake {

struct Parameters {
    float activity = 0.60f;   // Grain / trigger density
    float repeats  = 0.55f;   // Feedback / regeneration
    float mix      = 0.55f;   // Dry/wet balance (Main Knob 3)
    float time     = 0.40f;   // Subdivision / loop length
    float space    = 0.45f;   // Post-engine stereo reverb amount
    float filter   = 0.78f;   // Warm resonant low-pass filter

    float modDepth = 0.25f;   // Tape / pitch modulation depth
    float modRate  = 0.35f;   // Modulation speed
    float shimmer  = 0.45f;   // Pitch / octave / fifth harmonic blend
    float decay    = 0.65f;   // Space reverb decay
    float spread   = 0.70f;   // Stereo pan spread
    float level    = 0.50f;   // Output trim (0.5 = unity)

    int family     = 0;       // 0=Micro-Loop, 1=Granule, 2=Glitch
    int style      = 0;       // 0=A, 1=B, 2=C
    int bank       = 0;       // 0=Core (3 families), 1=Multi-Delay, 2=Reverse
    bool trails    = true;
    bool on        = true;
    bool hold      = false;
};

struct Voice {
    bool active = false;
    float readPos = 0.f;
    float length = 4800.f;
    float age = 0.f;
    float rate = 1.f;
    float targetRate = 1.f;
    float panL = 0.707f, panR = 0.707f;
    float gain = 1.f;
    bool reverse = false;
};

class Engine {
  public:
    static constexpr size_t kBufSamples = 192000; // 4.0 s @ 48 kHz per channel
    static constexpr size_t kRevLineLen = 4096;
    static constexpr size_t memorySamples = kBufSamples * 2 + kRevLineLen * 4;
    static constexpr int kVoices = 8;

    void init(float* mem, float rate = 48000.f) {
        sr = rate > 1000.f ? rate : 48000.f;
        ringL.init(mem, kBufSamples);
        ringR.init(mem + kBufSamples, kBufSamples);
        for (int i = 0; i < 4; ++i) {
            revLine[i] = mem + kBufSamples * 2 + i * kRevLineLen;
            for (size_t k = 0; k < kRevLineLen; ++k) revLine[i][k] = 0.f;
            revIdx[i] = 0;
            revLp[i] = 0.f;
        }
        ringL.clear();
        ringR.clear();
        for (auto& v : voices) v = {};
        writePos = 0;
        spawnClock = 0.f;
        stepCount = 0;
        modPhase = 0.f;
        revModPhase = 0.f;
        envFast = envSlow = 0.f;
        onsetCooldown = 0.f;
        lpL = lpR = lp2L = lp2R = 0.f;
        fbL = fbR = 0.f;
        wetSmooth = 0.f;
        rng.state = 0x51A7C05Du;
    }

    void process(float inL, float inR, float& outL, float& outR, const Parameters& p) {
        // Envelope / attack detector for musical phrase-triggered micro-loops
        const float monoIn = 0.5f * (inL + inR);
        const float absIn = std::fabs(monoIn);
        envFast += (absIn - envFast) * 0.015f;
        envSlow += (absIn - envSlow) * 0.0006f;
        if (onsetCooldown > 0.f) onsetCooldown -= 1.f;
        const bool onset = (envFast > envSlow * 1.45f + 0.012f) && onsetCooldown <= 0.f;
        if (onset) onsetCooldown = sr * 0.09f;

        // Write input + bounded feedback to circular stereo buffer unless Hold is latched
        if (!p.hold) {
            const float fbAmt = fb::clamp(p.repeats) * 0.68f;
            const float inFeed = p.on ? 1.f : 0.f;
            const float wL = std::tanh(inL * inFeed + fbL * fbAmt);
            const float wR = std::tanh(inR * inFeed + fbR * fbAmt);
            ringL.data[writePos] = wL;
            ringR.data[writePos] = wR;
            writePos = (writePos + 1) % kBufSamples;
        }

        // LFO modulation
        const float modHz = 0.15f + p.modRate * p.modRate * 5.5f;
        modPhase += modHz / sr;
        if (modPhase >= 1.f) modPhase -= 1.f;
        const float lfo = std::sin(modPhase * 6.2831853f);
        const float pitchMod = 1.f + lfo * p.modDepth * 0.035f;

        // Determine active algorithm (0..11)
        const int algo = (p.bank == 1) ? (9 + p.style)
                       : (p.bank == 2) ? (11)
                       : (p.family * 3 + p.style);

        // Compute base step/grain period from Time & Activity
        const float baseSec = 0.045f + p.time * p.time * 0.72f;
        const float densityScale = 1.6f - p.activity * 1.32f; // higher activity -> faster spawns
        const float intervalSamples = std::max(sr * 0.022f, sr * baseSec * densityScale * 0.45f);

        spawnClock += 1.f;
        bool shouldSpawn = (spawnClock >= intervalSamples);
        if (onset && (algo == 0 || algo == 5 || algo == 6 || algo == 7)) {
            shouldSpawn = true;
        }
        if (shouldSpawn) {
            spawnClock = 0.f;
            spawnVoice(algo, baseSec, p);
        }

        // Sum active stereo grain / micro-loop voices
        float sumL = 0.f, sumR = 0.f;
        int activeCount = 0;
        for (auto& v : voices) {
            if (!v.active) continue;
            ++activeCount;
            // Smooth pitch glide for Glide / Warp modes
            v.rate += (v.targetRate - v.rate) * 0.0008f;
            const float phase = v.age / v.length;
            if (phase >= 1.f) {
                v.active = false;
                continue;
            }
            // Click-free Hann / Tukey envelope
            const float env = 0.5f - 0.5f * std::cos(phase * 6.2831853f);
            const float sL = readLinear(ringL.data, v.readPos);
            const float sR = readLinear(ringR.data, v.readPos);
            const float mono = 0.5f * (sL + sR);
            const float sigL = sL * 0.65f + mono * 0.35f;
            const float sigR = sR * 0.65f + mono * 0.35f;
            sumL += sigL * env * v.panL * v.gain;
            sumR += sigR * env * v.panR * v.gain;

            const float step = v.rate * pitchMod * (v.reverse ? -1.f : 1.f);
            v.readPos += step;
            if (v.readPos >= float(kBufSamples)) v.readPos -= float(kBufSamples);
            if (v.readPos < 0.f) v.readPos += float(kBufSamples);
            v.age += 1.f;
        }

        // Gentle voice normalization
        const float norm = activeCount > 2 ? (1.45f / std::sqrt(float(activeCount))) : 1.0f;
        float wetL = std::tanh(sumL * norm * 1.15f);
        float wetR = std::tanh(sumR * norm * 1.15f);

        // Two-pole warm low-pass filter
        const float fc = 320.f * std::pow(45.f, fb::clamp(p.filter));
        const float g = std::min(0.85f, 1.f - std::exp(-6.2831853f * fc / sr));
        lpL += (wetL - lpL) * g;
        lp2L += (lpL - lp2L) * g;
        lpR += (wetR - lpR) * g;
        lp2R += (lpR - lp2R) * g;
        wetL = lp2L;
        wetR = lp2R;

        fbL = wetL;
        fbR = wetR;

        // Post-engine 4-line modulated FDN stereo Space reverb
        float revOutL = 0.f, revOutR = 0.f;
        if (p.space > 0.005f) {
            static constexpr int kPrime[4] = {1553, 1997, 2677, 3323};
            revModPhase += 0.31f / sr;
            if (revModPhase >= 1.f) revModPhase -= 1.f;
            const float rMod = std::sin(revModPhase * 6.2831853f) * 8.f;
            float tap[4];
            for (int i = 0; i < 4; ++i) {
                const float d = float(kPrime[i]) + (i & 1 ? -rMod : rMod);
                float rp = float(revIdx[i]) - d;
                if (rp < 0.f) rp += float(kRevLineLen);
                const int idx0 = int(rp) % int(kRevLineLen);
                const int idx1 = (idx0 + 1) % int(kRevLineLen);
                const float frac = rp - std::floor(rp);
                const float raw = revLine[i][idx0] + (revLine[i][idx1] - revLine[i][idx0]) * frac;
                revLp[i] += (raw - revLp[i]) * (0.28f + 0.52f * p.filter);
                tap[i] = revLp[i];
            }
            const float fbRev = 0.42f + fb::clamp(p.decay) * 0.49f;
            const float h0 = 0.5f * (tap[0] + tap[1] + tap[2] + tap[3]);
            const float h1 = 0.5f * (tap[0] - tap[1] + tap[2] - tap[3]);
            const float h2 = 0.5f * (tap[0] + tap[1] - tap[2] - tap[3]);
            const float h3 = 0.5f * (tap[0] - tap[1] - tap[2] + tap[3]);
            const float feedL = wetL * 0.55f + (p.on ? inL * 0.12f : 0.f);
            const float feedR = wetR * 0.55f + (p.on ? inR * 0.12f : 0.f);
            revLine[0][revIdx[0]] = std::tanh(feedL + h0 * fbRev);
            revLine[1][revIdx[1]] = std::tanh(feedR + h1 * fbRev);
            revLine[2][revIdx[2]] = std::tanh(feedL - h2 * fbRev);
            revLine[3][revIdx[3]] = std::tanh(feedR - h3 * fbRev);
            for (int i = 0; i < 4; ++i) revIdx[i] = (revIdx[i] + 1) % kRevLineLen;
            revOutL = 0.5f * (tap[0] + tap[2]);
            revOutR = 0.5f * (tap[1] + tap[3]);
        }

        const float spaceAmt = fb::clamp(p.space);
        const float procL = wetL * (1.f - spaceAmt * 0.35f) + revOutL * spaceAmt * 1.15f;
        const float procR = wetR * (1.f - spaceAmt * 0.35f) + revOutR * spaceAmt * 1.15f;

        const float targetWet = p.on ? fb::clamp(p.mix) : (p.trails ? fb::clamp(p.mix) : 0.f);
        wetSmooth += (targetWet - wetSmooth) * 0.004f;
        if (!p.on && !p.trails && wetSmooth < 0.0005f) wetSmooth = 0.f;

        const float dryGain = p.on ? (1.f - wetSmooth * 0.72f) : 1.f;
        const float outTrim = 0.5f + fb::clamp(p.level);
        outL = fb::safe((inL * dryGain + procL * wetSmooth * 1.25f) * outTrim);
        outR = fb::safe((inR * dryGain + procR * wetSmooth * 1.25f) * outTrim);
    }

  private:
    float sr = 48000.f;
    fb::BoundedRing ringL, ringR;
    float* revLine[4]{};
    size_t revIdx[4]{};
    float revLp[4]{};
    Voice voices[kVoices]{};
    size_t writePos = 0;
    float spawnClock = 0.f;
    unsigned stepCount = 0;
    float modPhase = 0.f, revModPhase = 0.f;
    float envFast = 0.f, envSlow = 0.f, onsetCooldown = 0.f;
    float lpL = 0.f, lpR = 0.f, lp2L = 0.f, lp2R = 0.f;
    float fbL = 0.f, fbR = 0.f;
    float wetSmooth = 0.f;
    fb::Random rng;

    static float readLinear(const float* buf, float pos) {
        int i0 = int(pos);
        if (i0 < 0) i0 += int(kBufSamples);
        i0 %= int(kBufSamples);
        const int i1 = (i0 + 1) % int(kBufSamples);
        const float frac = pos - std::floor(pos);
        return buf[i0] + (buf[i1] - buf[i0]) * frac;
    }

    float rand01() { return rng.next(); }

    void spawnVoice(int algo, float baseSec, const Parameters& p) {
        // Pick first inactive voice, or steal oldest
        int idx = 0;
        float maxAge = -1.f;
        for (int i = 0; i < kVoices; ++i) {
            if (!voices[i].active) { idx = i; break; }
            if (voices[i].age > maxAge) { maxAge = voices[i].age; idx = i; }
        }
        auto& v = voices[idx];
        v.active = true;
        v.age = 0.f;
        const unsigned st = stepCount++;

        // Stereo pan
        const float pan = 0.5f + (rand01() - 0.5f) * fb::clamp(p.spread);
        v.panL = std::cos(pan * 1.5707963f);
        v.panR = std::sin(pan * 1.5707963f);
        v.gain = 0.85f;
        v.reverse = false;

        // Default harmonic table for shimmer/intervals
        static constexpr float kHarm[5] = {1.0f, 1.4983f, 2.0f, 0.5f, 1.3348f};
        float rate = 1.0f;
        float targetRate = 1.0f;
        float lenSec = baseSec * (0.45f + 0.65f * rand01());
        float lookbackSec = baseSec * (0.3f + 1.8f * rand01());

        switch (algo) {
            case 0: // Mosaic: overlapping shimmering micro-loops
                rate = rand01() < p.shimmer ? kHarm[st % 4] : 1.0f;
                targetRate = rate;
                lenSec = baseSec * (0.65f + 0.5f * (st % 3) * 0.35f);
                lookbackSec = baseSec * (0.4f + 0.5f * (st % 4));
                v.reverse = (rand01() < 0.20f);
                break;
            case 1: // Seq: rhythmic quantized 8-step pitch sequence
                rate = kHarm[(st % 8) % 5];
                if (p.shimmer < 0.25f) rate = (st % 4 == 2) ? 1.4983f : 1.0f;
                targetRate = rate;
                lenSec = baseSec * 0.55f;
                lookbackSec = baseSec * (0.5f + 0.25f * (st % 4));
                v.reverse = (st % 4 == 3);
                break;
            case 2: // Glide: smooth pitch-gliding loops
                rate = (st & 1) ? 1.0f : (p.shimmer > 0.5f ? 2.0f : 0.5f);
                targetRate = (st & 1) ? (p.shimmer > 0.4f ? 1.4983f : 0.5f) : 1.0f;
                lenSec = baseSec * 1.1f;
                lookbackSec = baseSec * (0.5f + 1.1f * rand01());
                break;
            case 3: // Haze: lush dense granular cloud
                rate = rand01() < p.shimmer * 0.7f ? (rand01() < 0.5f ? 2.0f : 1.4983f) : 1.0f;
                targetRate = rate;
                lenSec = baseSec * (0.8f + 0.9f * rand01());
                lookbackSec = baseSec * (0.25f + 2.4f * rand01());
                v.reverse = (rand01() < 0.45f);
                break;
            case 4: // Tunnel: cascading multi-tap granular delay
                rate = (st % 3 == 0) ? 1.0f : (st % 3 == 1 ? (1.f + p.shimmer) : (1.f - 0.5f * p.shimmer));
                targetRate = rate;
                lenSec = baseSec * 0.75f;
                lookbackSec = baseSec * (0.35f + 0.45f * float(st % 5));
                break;
            case 5: // Strum: ascending/descending arpeggiated grain strums
                rate = kHarm[st % 4];
                targetRate = rate;
                lenSec = baseSec * 0.42f;
                lookbackSec = 0.04f + 0.06f * float(st % 4);
                break;
            case 6: // Blocks: beat-sliced staccato blocks
                rate = rand01() < p.shimmer * 0.5f ? 2.0f : 1.0f;
                targetRate = rate;
                lenSec = baseSec * 0.30f;
                lookbackSec = baseSec * (0.2f + 0.35f * float(st % 6));
                v.reverse = (st % 3 == 0);
                break;
            case 7: // Interrupt: micro-stutter & pitch-slip interruptions
                rate = (st % 5 == 0) ? 0.5f : ((st % 3 == 0) ? 2.0f : 1.0f);
                targetRate = rate;
                lenSec = baseSec * (0.18f + 0.25f * rand01());
                lookbackSec = 0.03f + baseSec * 0.35f * rand01();
                break;
            case 8: // Arp: tight tempo-locked pitch arpeggiator
                {
                    static constexpr float kArp[6] = {1.0f, 1.2599f, 1.4983f, 2.0f, 1.4983f, 1.2599f};
                    rate = kArp[st % 6];
                    targetRate = rate;
                    lenSec = baseSec * 0.38f;
                    lookbackSec = 0.05f + 0.12f * float(st % 3);
                }
                break;
            case 9: // Multi-Delay Pattern
                rate = rand01() < p.shimmer * 0.4f ? 1.4983f : 1.0f;
                targetRate = rate;
                lenSec = baseSec * 0.9f;
                lookbackSec = baseSec * (0.5f + 0.5f * float(st % 4));
                break;
            case 10: // Multi-Delay Warp
                rate = 1.0f + (rand01() - 0.5f) * 0.08f;
                targetRate = 1.0f + (rand01() - 0.5f) * 0.14f;
                lenSec = baseSec * 1.15f;
                lookbackSec = baseSec * (0.6f + 0.6f * float(st % 3));
                break;
            default: // Reverse phrase echoes
                rate = rand01() < p.shimmer * 0.6f ? 2.0f : 1.0f;
                targetRate = rate;
                lenSec = baseSec * 0.95f;
                lookbackSec = baseSec * (0.5f + 0.8f * rand01());
                v.reverse = true;
                break;
        }

        v.rate = rate;
        v.targetRate = targetRate;
        v.length = std::max(sr * 0.025f, std::min(sr * 1.6f, sr * lenSec));
        const float offset = std::max(sr * 0.015f, std::min(float(kBufSamples - 1024), sr * lookbackSec));
        v.readPos = float(writePos) - offset;
        if (v.readPos < 0.f) v.readPos += float(kBufSamples);
    }
};

} // namespace hhprismwake
