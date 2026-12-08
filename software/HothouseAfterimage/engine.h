#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "../shared/bounded-ring.h"
#include "../shared/clean-level.h"

namespace hhafterimage {

struct Parameters {
    float character = 0.35f;  // Module 1 amount (Drive / Fuzz / Swell)
    float movement  = 0.35f;  // Module 2 amount (Vibrato / Phaser / Tremolo)
    float mix       = 0.70f;  // Master dry/wet mix (Main Knob 3)
    float diffusion = 0.45f;  // Module 3 amount (Cascade / Space / Reverse)
    float texture   = 0.30f;  // Module 4 amount (Cassette / Broken / Filter)
    float tilt      = 0.50f;  // Tilt EQ (dark CCW <-> bright CW)

    float moveSpeed = 0.38f;  // Movement LFO speed
    float diffTime  = 0.45f;  // Delay time / Reverb size
    float diffFb    = 0.50f;  // Delay feedback / Reverb decay
    float drift     = 0.25f;  // Organic analog drift across modules
    float sweeten   = 0.30f;  // Input tape warmth & glue compression
    float level     = 0.50f;  // Output trim (0.5 = unity)

    int charMode    = 0;      // 0=Drive, 1=Fuzz, 2=Swell
    int moveMode    = 0;      // 0=Vibrato, 1=Phaser, 2=Tremolo
    int diffMode    = 0;      // 0=Cascade, 1=Space, 2=Reverse
    int texMode     = 0;      // 0=Cassette, 1=Broken, 2=Filter
    bool on         = true;
    bool gesture    = false;  // Right footswitch Gesture Hold (boosts/freezes Diffusion & Texture)
};

class Engine {
  public:
    static constexpr size_t kVibLen = 2048;
    static constexpr size_t kDelayLen = 96000; // 2.0 s stereo delay / reverse
    static constexpr size_t kRevLen = 4096;
    static constexpr size_t memorySamples = kVibLen * 2 + kDelayLen * 2 + kRevLen * 4;

    void init(float* mem, float rate = 48000.f) {
        sr = rate > 1000.f ? rate : 48000.f;
        vibL = mem;
        vibR = mem + kVibLen;
        delL = mem + kVibLen * 2;
        delR = delL + kDelayLen;
        for (int i = 0; i < 4; ++i) {
            revLine[i] = delR + kDelayLen + i * kRevLen;
            revIdx[i] = 0;
            revLp[i] = 0.f;
        }
        for (size_t i = 0; i < memorySamples; ++i) mem[i] = 0.f;
        vibWrite = 0;
        delWrite = 0;
        revReadPos = 0.f;
        revGrainPhase = 0.f;
        movePhase = 0.f;
        driftPhase = 0.f;
        wowPhase = 0.f;
        compEnv = 0.f;
        swellEnv = 0.f;
        swellGain = 1.f;
        for (int i = 0; i < 4; ++i) apL[i] = apR[i] = 0.f;
        cassLpL = cassLpR = 0.f;
        filtLpL = filtLpR = filtHpL = filtHpR = 0.f;
        tiltLpL = tiltLpR = 0.f;
        holdL = holdR = 0.f;
        crushCounter = 0;
        wetSmooth = 0.f;
        rng.state = 0xC408A123u;
    }

    void process(float inL, float inR, float& outL, float& outR, const Parameters& p) {
        // Slow organic Drift LFO (0.11 Hz)
        driftPhase += 0.11f / sr;
        if (driftPhase >= 1.f) driftPhase -= 1.f;
        const float driftVal = std::sin(driftPhase * 6.2831853f) * fb::clamp(p.drift);

        float l = inL, r = inR;

        // Input Sweeten / glue compression
        const float sw = fb::clamp(p.sweeten);
        if (sw > 0.01f) {
            const float lvl = std::max(std::fabs(l), std::fabs(r));
            compEnv += (lvl - compEnv) * (lvl > compEnv ? 0.01f : 0.0005f);
            const float comp = 1.f / (1.f + compEnv * sw * 3.5f);
            const float makeup = 1.f + sw * 0.45f;
            l = std::tanh(l * comp * makeup);
            r = std::tanh(r * comp * makeup);
        }

        // === MODULE 1: CHARACTER (Drive / Fuzz / Swell) ===
        const float chAmt = fb::clamp(p.character);
        if (chAmt > 0.005f) {
            if (p.charMode == 0) {
                // Warm asymmetrical tube Drive (level-matched!)
                const float drive = 1.f + chAmt * chAmt * 14.f;
                const float dl = std::tanh((l * drive) + 0.12f * chAmt) - std::tanh(0.12f * chAmt);
                const float dr = std::tanh((r * drive) + 0.12f * chAmt) - std::tanh(0.12f * chAmt);
                const float norm = 1.f / std::sqrt(1.f + chAmt * 3.5f);
                l = fb::mix(l, dl * norm * 1.15f, chAmt);
                r = fb::mix(r, dr * norm * 1.15f, chAmt);
            } else if (p.charMode == 1) {
                // Velcro / octave-edge Fuzz (level-matched!)
                const float gain = 1.f + chAmt * 28.f;
                auto fuzzFn = [&](float x) {
                    const float y = x * gain;
                    const float clipped = y / (1.f + std::fabs(y));
                    return std::tanh(clipped * 1.8f + clipped * clipped * 0.35f);
                };
                const float norm = 0.55f / (1.f + chAmt * 0.35f);
                l = fb::mix(l, fuzzFn(l) * norm, chAmt);
                r = fb::mix(r, fuzzFn(r) * norm, chAmt);
            } else {
                // Auto-volume Swell
                const float lvl = std::max(std::fabs(l), std::fabs(r));
                const bool playing = lvl > 0.012f;
                if (!playing && swellEnv < 0.008f) swellGain = 0.f;
                swellEnv += (lvl - swellEnv) * 0.002f;
                const float attackRate = 1.f / (sr * (0.04f + chAmt * 0.65f));
                const float releaseRate = 1.f / (sr * 0.15f);
                if (playing) swellGain = std::min(1.f, swellGain + attackRate);
                else swellGain = std::max(0.f, swellGain - releaseRate);
                const float sg = swellGain * swellGain;
                l = fb::mix(l, l * sg, chAmt);
                r = fb::mix(r, r * sg, chAmt);
            }
        }

        // === MODULE 2: MOVEMENT (Vibrato / Phaser / Tremolo) ===
        const float mvAmt = fb::clamp(p.movement + (p.gesture ? 0.25f : 0.f));
        const float mvHz = (0.18f + p.moveSpeed * p.moveSpeed * 7.5f) * (1.f + driftVal * 0.18f);
        movePhase += mvHz / sr;
        if (movePhase >= 1.f) movePhase -= 1.f;
        const float sinL = std::sin(movePhase * 6.2831853f);
        const float sinR = std::cos(movePhase * 6.2831853f); // 90 deg stereo quadrature!

        vibL[vibWrite] = l;
        vibR[vibWrite] = r;
        if (mvAmt > 0.005f) {
            if (p.moveMode == 0) {
                // Stereo Vibrato / Chorus warble
                const float depthSamples = 18.f + mvAmt * 260.f;
                const float dL = 320.f + sinL * depthSamples;
                const float dR = 320.f + sinR * depthSamples;
                const float vL = readRing(vibL, kVibLen, float(vibWrite) - dL);
                const float vR = readRing(vibR, kVibLen, float(vibWrite) - dR);
                l = fb::mix(l, vL, mvAmt * 0.85f);
                r = fb::mix(r, vR, mvAmt * 0.85f);
            } else if (p.moveMode == 1) {
                // 4-stage stereo Allpass Phaser
                const float fL = 220.f + (0.5f + 0.5f * sinL) * 2400.f;
                const float fR = 220.f + (0.5f + 0.5f * sinR) * 2400.f;
                const float aL = (1.f - 3.14159f * fL / sr) / (1.f + 3.14159f * fL / sr);
                const float aR = (1.f - 3.14159f * fR / sr) / (1.f + 3.14159f * fR / sr);
                float pl = l, pr = r;
                for (int s = 0; s < 4; ++s) {
                    const float yl = -aL * pl + apL[s];
                    apL[s] = pl + aL * yl;
                    pl = yl;
                    const float yr = -aR * pr + apR[s];
                    apR[s] = pr + aR * yr;
                    pr = yr;
                }
                l = fb::mix(l, 0.5f * (l + pl), mvAmt);
                r = fb::mix(r, 0.5f * (r + pr), mvAmt);
            } else {
                // Stereo optical Tremolo
                const float gL = 1.f - mvAmt * (0.45f + 0.45f * sinL);
                const float gR = 1.f - mvAmt * (0.45f + 0.45f * sinR);
                l *= gL;
                r *= gR;
            }
        }
        vibWrite = (vibWrite + 1) % kVibLen;

        // === MODULE 3: DIFFUSION (Cascade / Space / Reverse) ===
        const float dfAmt = fb::clamp(p.diffusion + (p.gesture ? 0.30f : 0.f));
        const float dfFb = fb::clamp(p.diffFb + (p.gesture ? 0.28f : 0.f));
        if (p.diffMode == 0 || p.diffMode == 2) {
            // Stereo Delay (Cascade or Reverse)
            const float delaySamplesL = std::max(sr * 0.04f, sr * (0.06f + p.diffTime * p.diffTime * 1.15f));
            const float delaySamplesR = delaySamplesL * 0.75f; // Musical dotted-8th stereo offset
            float tapL = 0.f, tapR = 0.f;
            if (p.diffMode == 0) {
                const float driftSamp = driftVal * 28.f;
                tapL = readRing(delL, kDelayLen, float(delWrite) - delaySamplesL - driftSamp);
                tapR = readRing(delR, kDelayLen, float(delWrite) - delaySamplesR + driftSamp);
            } else {
                // Reverse stereo delay with smooth crossfade window
                const float chunkLen = std::max(sr * 0.08f, delaySamplesL);
                revGrainPhase += 1.f / chunkLen;
                if (revGrainPhase >= 1.f) {
                    revGrainPhase -= 1.f;
                    revReadPos = float(delWrite);
                }
                const float win = 0.5f - 0.5f * std::cos(revGrainPhase * 6.2831853f);
                const float pos = revReadPos - revGrainPhase * chunkLen;
                tapL = readRing(delL, kDelayLen, pos) * win * 1.35f;
                tapR = readRing(delR, kDelayLen, pos - 640.f) * win * 1.35f;
            }
            if (!p.gesture) {
                const float fb = dfFb * 0.78f;
                delL[delWrite] = std::tanh(l + tapR * fb); // Cross-channel Cascade
                delR[delWrite] = std::tanh(r + tapL * fb);
            }
            delWrite = (delWrite + 1) % kDelayLen;
            l = fb::mix(l, l * 0.7f + tapL * 0.95f, dfAmt);
            r = fb::mix(r, r * 0.7f + tapR * 0.95f, dfAmt);
        } else {
            // Lush 4-line stereo FDN Space reverb
            static constexpr int kPrime[4] = {1429, 1901, 2539, 3187};
            float tap[4];
            for (int i = 0; i < 4; ++i) {
                const float d = float(kPrime[i]) * (0.65f + 0.55f * p.diffTime);
                const float rp = float(revIdx[i]) - d;
                const float raw = readRing(revLine[i], kRevLen, rp);
                revLp[i] += (raw - revLp[i]) * 0.45f;
                tap[i] = revLp[i];
            }
            const float fbRev = p.gesture ? 0.96f : (0.40f + dfFb * 0.52f);
            const float h0 = 0.5f * (tap[0] + tap[1] + tap[2] + tap[3]);
            const float h1 = 0.5f * (tap[0] - tap[1] + tap[2] - tap[3]);
            const float h2 = 0.5f * (tap[0] + tap[1] - tap[2] - tap[3]);
            const float h3 = 0.5f * (tap[0] - tap[1] - tap[2] + tap[3]);
            const float feed = p.gesture ? 0.08f : 0.5f;
            revLine[0][revIdx[0]] = std::tanh(l * feed + h0 * fbRev);
            revLine[1][revIdx[1]] = std::tanh(r * feed + h1 * fbRev);
            revLine[2][revIdx[2]] = std::tanh(l * feed - h2 * fbRev);
            revLine[3][revIdx[3]] = std::tanh(r * feed - h3 * fbRev);
            for (int i = 0; i < 4; ++i) revIdx[i] = (revIdx[i] + 1) % kRevLen;
            const float revL = 0.5f * (tap[0] + tap[2]);
            const float revR = 0.5f * (tap[1] + tap[3]);
            l = fb::mix(l, l * 0.65f + revL * 1.15f, dfAmt);
            r = fb::mix(r, r * 0.65f + revR * 1.15f, dfAmt);
        }

        // === MODULE 4: TEXTURE (Cassette / Broken / Filter) ===
        const float txAmt = fb::clamp(p.texture + (p.gesture ? 0.25f : 0.f));
        if (txAmt > 0.005f) {
            if (p.texMode == 0) {
                // Lo-fi Cassette (bandlimit + soft tape saturation + subtle hiss)
                const float g = 0.62f - txAmt * 0.46f;
                cassLpL += (l - cassLpL) * g;
                cassLpR += (r - cassLpR) * g;
                const float hiss = (rng.next() - 0.5f) * txAmt * 0.008f;
                l = fb::mix(l, std::tanh(cassLpL * (1.f + txAmt * 1.4f)) + hiss, txAmt);
                r = fb::mix(r, std::tanh(cassLpR * (1.f + txAmt * 1.4f)) + hiss, txAmt);
            } else if (p.texMode == 1) {
                // Broken (sample-rate reduction + bit crush)
                const int holdN = 1 + int(txAmt * txAmt * 18.f);
                if (++crushCounter >= holdN) {
                    crushCounter = 0;
                    const float steps = 64.f - txAmt * 52.f;
                    holdL = std::round(l * steps) / steps;
                    holdR = std::round(r * steps) / steps;
                }
                l = fb::mix(l, holdL, txAmt);
                r = fb::mix(r, holdR, txAmt);
            } else {
                // Vintage Filter (LP CCW <-> flat noon <-> HP CW)
                const float fc = 180.f * std::pow(60.f, 1.f - txAmt * 0.85f);
                const float g = std::min(0.85f, 1.f - std::exp(-6.2831853f * fc / sr));
                filtLpL += (l - filtLpL) * g;
                filtLpR += (r - filtLpR) * g;
                l = fb::mix(l, filtLpL, txAmt);
                r = fb::mix(r, filtLpR, txAmt);
            }
        }

        // === MASTER TILT EQ ===
        const float tiltAmt = (fb::clamp(p.tilt) - 0.5f) * 2.f; // -1 dark .. +1 bright
        const float tg = 0.14f;
        tiltLpL += (l - tiltLpL) * tg;
        tiltLpR += (r - tiltLpR) * tg;
        const float hiL = l - tiltLpL;
        const float hiR = r - tiltLpR;
        l = tiltLpL * (1.f - tiltAmt * 0.35f) + hiL * (1.f + tiltAmt * 0.55f);
        r = tiltLpR * (1.f - tiltAmt * 0.35f) + hiR * (1.f + tiltAmt * 0.55f);

        // Master bypass & dry/wet mix
        const float targetWet = p.on ? fb::clamp(p.mix) : 0.f;
        wetSmooth += (targetWet - wetSmooth) * 0.004f;
        if (!p.on && wetSmooth < 0.0005f) wetSmooth = 0.f;

        const float outTrim = 0.5f + fb::clamp(p.level);
        outL = fb::safe(fb::mix(inL, l, wetSmooth) * outTrim);
        outR = fb::safe(fb::mix(inR, r, wetSmooth) * outTrim);
    }

  private:
    float sr = 48000.f;
    float *vibL = nullptr, *vibR = nullptr, *delL = nullptr, *delR = nullptr;
    float* revLine[4]{};
    size_t vibWrite = 0, delWrite = 0, revIdx[4]{};
    float revLp[4]{};
    float revReadPos = 0.f, revGrainPhase = 0.f;
    float movePhase = 0.f, driftPhase = 0.f, wowPhase = 0.f;
    float compEnv = 0.f, swellEnv = 0.f, swellGain = 1.f;
    float apL[4]{}, apR[4]{};
    float cassLpL = 0.f, cassLpR = 0.f;
    float filtLpL = 0.f, filtLpR = 0.f, filtHpL = 0.f, filtHpR = 0.f;
    float tiltLpL = 0.f, tiltLpR = 0.f;
    float holdL = 0.f, holdR = 0.f;
    int crushCounter = 0;
    float wetSmooth = 0.f;
    fb::Random rng;

    static float readRing(const float* buf, size_t len, float pos) {
        while (pos < 0.f) pos += float(len);
        while (pos >= float(len)) pos -= float(len);
        const size_t i0 = size_t(pos) % len;
        const size_t i1 = (i0 + 1) % len;
        const float frac = pos - std::floor(pos);
        return buf[i0] + (buf[i1] - buf[i0]) * frac;
    }
};

} // namespace hhafterimage
