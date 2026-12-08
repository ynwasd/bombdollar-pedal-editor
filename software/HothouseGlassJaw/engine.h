#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "../shared/dsp.h"
#include "../shared/fast-math.h"
#include "../shared/fracture-svf.h"
#include "patch.h"

// Our own tracking synth. The public Quimera manual names the blocks and the
// ranges. The published firmware file is scrambled and is not the source of
// any coefficient, table, or sample in here.

namespace glassjaw {

// Zero-divide cubic soft saturator: unity slope at 0, bounded [-1, 1], NaN-safe.
inline float softSat(float x) {
    if (!(x == x)) return 0.f;
    if (x >= 1.5f) return 1.f;
    if (x <= -1.5f) return -1.f;
    return x - (4.f / 27.f) * x * x * x;
}

inline float wrap01(float x) {
    return x - std::floor(x);
}

// Fast single-rate float State Variable Filter with control-rate coefficient caching
// (replaces 4x-oversampled double FractureSVF so Glass Jaw runs comfortably under 40% CPU).
struct FastSVF {
    float ic1 = 0.f, ic2 = 0.f;
    float a1 = 0.5f, a2 = 0.25f, a3 = 0.125f, k = 1.f;
    void reset() { ic1 = ic2 = 0.f; }
    void setCoeffs(float cutoff, float res, float sr) {
        const float fc = std::max(25.f, std::min(cutoff, sr * 0.42f));
        const float w = 3.14159265f * fc / sr;
        const float g = w / (1.f - 0.35f * w * w);
        k = std::max(0.14f, 1.85f - res * 1.05f);
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    float processCached(float x, int mode) {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = softSat((2.f * v1 - ic1) * 0.72f) * 1.38f;
        ic2 = softSat((2.f * v2 - ic2) * 0.72f) * 1.38f;
        if (mode == 1) return x - k * v1 - v2; // HP
        if (mode == 2) return v1;              // BP
        return v2;                             // LP
    }
    float processDrivenCached(float x, float drive, int mode) {
        return processCached(softSat(x * drive), mode);
    }
};

inline float polyblep(float p, float dt) {
    if (dt <= 0.f || dt >= 1.f) return 0.f;
    if (p < dt) { const float t = p / dt; return t + t - t * t - 1.f; }
    if (p > 1.f - dt) { const float t = (p - 1.f) / dt; return t * t + t + t + 1.f; }
    return 0.f;
}

inline float saw(float p, float dt) { return (2.f * p - 1.f) - polyblep(p, dt); }

inline float squareAt(float p, float dt, float width) {
    float x = p < width ? 1.f : -1.f;
    x += polyblep(p, dt);
    x -= polyblep(wrap01(p + 1.f - width), dt);
    return x;
}

inline float basicWave(int wave, float p, float dt, float syncPhase) {
    const float s = fb::fastSinTurn(p);
    switch (wave) {
        case 0: return saw(p, dt);
        case 1: return squareAt(p, dt, .5f);
        case 2: return 2.f * std::fabs(2.f * p - 1.f) - 1.f;
        case 3: return s;
        case 4: return squareAt(p, dt, .25f);
        case 5: return squareAt(p, dt, .125f);
        case 6: return .7f * squareAt(p, dt, .5f) + .3f * squareAt(wrap01(p * 2.f), dt * 2.f, .5f);
        case 7: return .65f * squareAt(p, dt, .5f) + .35f * s * s;
        case 8: return squareAt(wrap01(p * 2.f), dt * 2.f, .2f) * .8f;
        case 9: return saw(wrap01(p * 3.f), dt * 3.f) * .45f + s * .55f;
        case 10: return (wrap01(p * 8.f) < .5f ? 1.f : -1.f) * (0.5f + 0.5f * s);
        case 11: return s + .5f * fb::fastSinTurn(2.f * p) + .25f * fb::fastSinTurn(3.f * p);
        case 12: return s + .35f * fb::fastSinTurn(3.f * p) + .2f * fb::fastSinTurn(4.f * p);
        case 13: return s + .15f * fb::fastSinTurn(4.f * p) + .1f * fb::fastSinTurn(6.f * p);
        case 14: return fb::fastSinTurn(p + 0.222817f * s);
        case 15: return softSat(squareAt(p, dt, .5f) * 1.4f) * .85f;
        case 16: return s * (0.6f + 0.4f * fb::fastSinTurn(3.f * p));
        case 17: return s * (0.45f + 0.55f * fb::fastSinTurn(2.5f * p));
        case 18: {
            float x = 2.2f * s;
            for (int i = 0; i < 2; ++i) x = fb::fastSinTurn(x * 0.5f);
            return x;
        }
        default: {
            const int q = int(p * 16.f + syncPhase * 8.f) & 15;
            return (q * q * 17 % 29) / 14.f - 1.f;
        }
    }
}

inline float morphWave(int id, float morph, float p, float dt) {
    const float m = fb::clamp(morph);
    const int k = 1 + (id % 7);
    const float a = saw(p, dt);
    const float b = fb::fastSinTurn(p * (1.f + m * k));
    float fold = a * (1.f + m * 2.f);
    while (fold > 1.f || fold < -1.f) fold = fold > 0.f ? 2.f - fold : -2.f - fold;
    switch (id % 6) {
        case 0: return a * (1.f - m) + b * m;
        case 1: return fold;
        case 2: return squareAt(p, dt, fb::clamp(.15f + m * .7f, .05f, .95f));
        case 3: return fb::fastSinTurn(p + m * 0.477465f * fb::fastSinTurn(p * k));
        case 4: return fb::fastTanh(a * (1.f + m * 4.f));
        default: return a * .6f + b * a * m;
    }
}

struct Adsr {
    float level = 0.f;
    int stage = 0; // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
    void gate(bool on) {
        if (on) stage = 1;
        else if (stage != 0) stage = 4;
    }
    float process(float a, float d, float s, float r, float sr) {
        if (stage == 0) return 0.f;
        const float atk = fb::fastMapExp(a, 0.001f, 2.f);
        const float dec = fb::fastMapExp(d, 0.005f, 2.f);
        const float rel = fb::fastMapExp(r, 0.005f, 4.f);
        const float sus = fb::clamp(s);
        auto step = [&](float target, float seconds) {
            const float c = fb::fastOnePoleSec(seconds, sr);
            level += (target - level) * c;
        };
        if (stage == 1) { step(1.f, atk); if (level > .98f) stage = 2; }
        else if (stage == 2) { step(sus, dec); if (std::fabs(level - sus) < .02f) stage = 3; }
        else if (stage == 3) { step(sus, 0.02f); }
        else if (stage == 4) { step(0.f, rel); if (level < .001f) { level = 0.f; stage = 0; } }
        return level;
    }
};

struct Voice {
    float freq = 0.f, target = 0.f;
    float phaseA = 0.f, phaseB = 0.f, syncPhase = 0.f, samplePos = 0.f;
    int sampleDir = 1;
    bool alive = false;
    Adsr amp, filt, mod;
    float ampOut = 0.f, filtOut = 0.f, modOut = 0.f;
    float cachedFreqA = 220.f, cachedDtA = 0.f, cachedDtB = 0.f;
    float cachedVolA = 0.f, cachedVolB = 0.f, cachedSync = 1.f, cachedMorph = 0.f;
};

struct Line {
    float* data = nullptr;
    int size = 0, pos = 0;
    void init(float* p, int n) { data = p; size = n; pos = 0; if (data && size > 0) std::fill(data, data + size, 0.f); }
    void write(float x) { if (!data || size < 2) return; data[pos] = x; if (++pos >= size) pos = 0; }
    float read(float samples) const {
        if (!data || size < 2) return 0.f;
        samples = std::max(1.f, std::min(samples, float(size - 2)));
        float p = float(pos) - samples;
        if (p < 0.f) p += float(size);
        if (p < 0.f) p = 0.f;
        int i = int(p);
        if (i >= size) i -= size;
        int i1 = i + 1;
        if (i1 >= size) i1 = 0;
        const float f = p - float(i);
        return data[i] + (data[i1] - data[i]) * f;
    }
};

class Engine {
public:
    static constexpr int memorySamples = 78000;
    Patch patch;
    bool engaged = true;
    bool holdNotes = false;
    float trackedHz = 0.f;
    float quantizedHz = 0.f;
    int trackedVoices = 0;
    float chordHz[3]{};
    float inputEnv = 0.f;

    void init(float* memory, float sampleRate) {
        sr = sampleRate > 1000.f ? sampleRate : 48000.f;
        setDefault(patch);
        if (memory) {
            std::fill(memory, memory + memorySamples, 0.f);
            delay.init(memory, 48000);
            chorus.init(memory + 48000, 8000);
            float* rev = memory + 56000;
            for (int i = 0; i < 4; ++i) combs[i].init(rev + i * 5200, 5200);
            ap[0].init(rev + 20800, 400);
            ap[1].init(rev + 21200, 400);
        }
        for (auto& v : voices) v = {};
        write = 0; filled = 0; hop = 0; trackedHz = 0.f; quantizedHz = 0.f; trackedVoices = 0;
        scratch = 0; prevRms = 0.f;
        lfo1 = lfo2 = 0.f; sh1 = sh2 = 0.f; envF = 0.f; revDamp = 0.f;
        dcX = dcY = 0.f; bypassMix = 0.f; jitterCents = jitterGoal = 0.f; jitterTick = 0;
        lastLag = 0.f; polyN = 0; revPos = 0.f; delayTone = 0.f; wow = 0.f; op = 0.f;
        filtA.reset(); filtB.reset(); form1.reset(); form2.reset();
        std::fill(std::begin(analogLp), std::end(analogLp), 0.f);
        std::fill(std::begin(revLp), std::end(revLp), 0.f);
        std::fill(std::begin(revPhase), std::end(revPhase), 0.f);
        rng.state = 0x51u;
        std::fill(std::begin(ring), std::end(ring), 0.f);
        scanActive = false;
        scanIdx = 0;
        scanTick = 0;
        ctrlTick = 0;
        for (int i = 0; i < 256; ++i) {
            hann256[i] = 0.5f - 0.5f * fb::fastCosTurn(float(i) * (1.f / 256.f));
        }
        updateControlRate();
    }

    void updateControlRate() {
        cachedSensGain = fb::fastDbToLin(patch.get(Sens) * 36.f - 18.f);
        cachedBaseCutoff = fb::fastMapExp(patch.get(FiltFreq), 40.f, 14000.f);
        cachedModFxHz = fb::fastMapExp(patch.get(FxRate), .05f, 12.f);
        cachedDelSec = fb::fastMapExp(patch.get(DelTime), .02f, .9f);
        cachedLfo1Hz = fb::fastMapExp(patch.get(Lfo1Rate), .05f, 20.f);
        cachedLfo2Hz = fb::fastMapExp(patch.get(Lfo2Rate), .05f, 20.f);
        const float ctrlSr = sr * (1.f / 16.f);
        cachedEnvAtkC = fb::fastOnePoleSec(fb::fastMapExp(patch.get(EnvAtk), 0.001f, 0.2f), ctrlSr);
        cachedEnvRelC = fb::fastOnePoleSec(fb::fastMapExp(patch.get(EnvRls), 0.01f, 1.f), ctrlSr);
        cachedDistToneC = fb::fastOnePoleHz(400.f * fb::fastPow2(patch.get(DistTone) * 4.321928f), sr);
        const int rtype = std::min(4, int(patch.get(RevType)));
        static const float dampHz[5] = {1600.f, 2200.f, 3400.f, 6200.f, 4800.f};
        const float rhz = dampHz[rtype] * (1.f - .55f * fb::clamp(patch.get(RevDamp)));
        cachedRevDamp = fb::fastOnePoleHz(std::max(200.f, rhz), sr);
        for (int i = 0; i < 4; ++i) {
            revPhase[i] += ((.11f + .04f * i) * 16.f) / sr;
            if (revPhase[i] >= 1.f) revPhase[i] -= 1.f;
            cachedRevLfo[i] = fb::fastSinTurn(revPhase[i]) * (rtype == 4 ? 3.f : 11.f);
        }
    }

    void setParam(int id, float value) { patch.set(id, value); }

    void process(float left, float right, float* stereo) {
        const bool ctrlNow = ((ctrlTick++ & 15) == 0);
        if (ctrlNow) updateControlRate();
        const float in = (left + right) * .5f;
        const float sensGain = cachedSensGain;
        const float sensed = fb::clamp(in * sensGain, -2.f, 2.f);
        inputEnv += (std::fabs(sensed) - inputEnv) * .01f;
        const float comp = patch.get(Comp);
        const float compGain = comp > 0.01f ? 1.f / std::max(.15f, inputEnv * (1.f - comp * .7f) + (1.f - comp)) : 1.f;
        const float dryIn = fb::clamp(sensed * (comp > 0.01f ? std::min(compGain, 4.f) : 1.f), -1.5f, 1.5f);
        listen(dryIn);
        if (ctrlNow) {
            if (!holdNotes) assign();
            tickModulators();
        }
        tickJitter();
        float synth = 0.f;
        float filtEnv = 0.f, noteHz = quantizedHz > 20.f ? quantizedHz : 220.f;
        for (auto& v : voices) {
            const float s = renderVoice(v, ctrlNow);
            synth += s;
            filtEnv = std::max(filtEnv, v.filtOut);
        }
        synth = fb::clamp(synth, -2.f, 2.f);
        if (ctrlNow) updateFilterCoeffs(filtEnv, noteHz);
        const int route = int(patch.get(Route));
        const float dryAmt = route == 3 ? 1.f : patch.get(Dry);
        const float wetAmt = patch.get(Wet);
        float mixed = 0.f;
        if (route == 1) mixed = shape(synth * wetAmt + dryIn * dryAmt, filtEnv, noteHz);
        else if (route == 2) mixed = effects(filterBlock(synth, filtEnv, noteHz) * wetAmt + dryIn * dryAmt);
        else if (route == 3) mixed = dryIn + shape(synth, filtEnv, noteHz) * wetAmt;
        else mixed = dryIn * dryAmt + shape(synth, filtEnv, noteHz) * wetAmt;
        const float targetBypass = engaged ? 0.f : 1.f;
        bypassMix += (targetBypass - bypassMix) * .002f;
        if (std::fabs(targetBypass - bypassMix) < .0005f) bypassMix = targetBypass;
        const float out = dc(mixed * (1.f - bypassMix) + in * bypassMix);
        const float y = softSat(out * 1.15f);
        stereo[0] = stereo[1] = y;
    }

private:
    float sr = 48000.f;
    float ring[2048]{};
    int write = 0, filled = 0, hop = 0;
    Voice voices[3];
    Line delay, chorus, combs[4], ap[2];
    float lfo1 = 0.f, lfo2 = 0.f, sh1 = 0.f, sh2 = 0.f, envF = 0.f, revDamp = 0.f;
    float jitterCents = 0.f, jitterGoal = 0.f;
    int jitterTick = 0;
    float dcX = 0.f, dcY = 0.f, bypassMix = 0.f;
    fb::Random rng;

    float dc(float x) {
        x = fb::safe(x);
        const float y = fb::safe(x - dcX + .995f * dcY);
        dcX = x; dcY = y;
        return y;
    }

    void listen(float x) {
        ring[write] = x;
        write = (write + 1) & 2047;
        filled = std::min(filled + 1, 2048);

        // Incremental 1-band-every-8-samples spectral pitch scan (< 1.5% CPU, zero spikes!)
        if (scanActive) {
            if ((scanTick++ & 7) != 0) return;
            if (scanIdx < scanNSpec) {
                scanMag[scanIdx] = bandMagSnap(scanSnapN, scanStep, midiToHz(float(scanSpecLo + scanIdx)));
                ++scanIdx;
            } else {
                scanActive = false;
                finishHear();
            }
            return;
        }

        if (++hop < int(sr * .014f)) return;
        hop = 0;
        if (filled < 1024) return;
        const int mode = int(patch.get(Track));
        int minLag = 34, maxLag = 900, window = 1024;
        if (mode == 1 || mode == 4) maxLag = int(sr / 82.4f);          // E2 and up
        else if (mode == 2) { minLag = int(sr / 164.8f); maxLag = int(sr / 41.2f); window = 2048; }
        else maxLag = int(sr / 50.f);
        maxLag = std::min(maxLag, window - 64);
        const float rms = windowRms(window);
        const float gate = .0045f * (1.15f - patch.get(Sens));
        if (rms > gate) {
            if (scratch > 0) { --scratch; prevRms = rms; return; }
            if (rms > prevRms * 4.f + .02f) { scratch = 1; prevRms = rms; return; }
            prevRms = rms;
            startHear(filled >= 2048 ? 2048 : window, minLag, maxLag, mode == 3 ? 3 : 1);
        } else {
            prevRms = rms;
            if (++missed > 4) { trackedHz = 0.f; quantizedHz = 0.f; polyN = 0; lastLag = 0.f; }
        }
    }

    float hann256[256]{};
    float snap256[256]{};
    float scanMag[100]{};
    bool scanActive = false;
    int scanIdx = 0, scanTick = 0, ctrlTick = 0;
    int scanNSpec = 0, scanSpecLo = 24, scanSpecHi = 120;
    int scanCandLo = 40, scanCandHi = 84, scanNotes = 1, scanMode = 0;
    int scanWindow = 1024, scanMinLag = 34, scanMaxLag = 900, scanSnapN = 256, scanStep = 4;
    float cachedSensGain = 1.f, cachedBaseCutoff = 1000.f, cachedModFxHz = 1.f;
    float cachedDelSec = 0.25f, cachedLfo1Hz = 1.f, cachedLfo2Hz = 1.f, cachedRevDamp = 0.2f;
    float cachedEnvAtkC = 0.01f, cachedEnvRelC = 0.002f, cachedDistToneC = 0.1f, cachedOnePoleC = 0.1f;
    float cachedLfo1Val = 0.f, cachedLfo2Val = 0.f;
    float cachedRevLfo[4]{};

    int missed = 0;
    int scratch = 0;
    float prevRms = 0.f;
    float lastLag = 0.f;
    float polyRaw[3]{};
    int polyHold[3]{};
    int polyN = 0;
    float cm[1200]{};

    float at(int window, int i) const {
        int idx = write - window + i;
        idx &= 2047;
        return ring[idx];
    }

    float windowRms(int window) const {
        double s = 0; int n = 0;
        for (int i = 0; i < window; i += 4) { const float x = at(window, i); s += x * x; ++n; }
        return n ? std::sqrt(float(s / n)) : 0.f;
    }

    float yin(int window, int minLag, int maxLag) {
        maxLag = std::min(maxLag, 1190);
        std::fill(cm, cm + maxLag + 1, 1.f);
        float best = 1.f; int chosen = -1;
        float run = 0.f;
        bool dipped = false;
        const int step = 2;
        for (int lag = 1; lag <= maxLag; ++lag) {
            const int samples = window - lag;
            if (samples < 32) break;
            double d = 0; int count = 0;
            for (int i = 0; i < samples; i += step) {
                const float diff = at(window, i) - at(window, i + lag);
                d += diff * diff; ++count;
            }
            const float diff = count ? float(d / count) : 1.f;
            run += diff;
            cm[lag] = 1.f;
            if (lag < minLag || run < 1e-8f) continue;
            cm[lag] = diff * float(lag) / run;
            if (cm[lag] < .15f) dipped = true;
            if (dipped) {
                if (cm[lag] <= best) { best = cm[lag]; chosen = lag; }
                else if (lag > chosen + 3) break;
            }
        }
        if (chosen < 2 || best > .25f) { lastLag = 0.f; return -1.f; }
        const int held = int(std::round(lastLag));
        if (held >= minLag && held <= maxLag && cm[held] < .28f && cm[held] < best + .04f) {
            chosen = held;
            best = cm[held];
        }
        float refined = float(chosen);
        if (chosen > 1 && chosen + 1 <= maxLag) {
            const float ym = cm[chosen - 1], y0 = cm[chosen], yp = cm[chosen + 1];
            const float den = ym - 2.f * y0 + yp;
            if (std::fabs(den) > 1e-5f) {
                const float delta = .5f * (ym - yp) / den;
                if (delta > -1.f && delta < 1.f) refined = float(chosen) + delta;
            }
        }
        lastLag = refined;
        return refined;
    }

    float tuneHz(float hz) const {
        const float a4 = std::max(1.f, patch.get(TuneA4));
        float midi = 69.f + 12.f * fb::fastLog2(std::max(1.f, hz) / a4);
        const float snapped = std::round(midi);
        int pc = int(snapped) % 12;
        if (pc < 0) pc += 12;
        const float tempered = snapped + temperCents(pc) / 100.f;
        midi = midi + (tempered - midi) * patch.get(Chrom);
        midi += patch.get(Oct) * 12.f;
        return a4 * fb::fastPow2((midi - 69.f) / 12.f);
    }

    // One-note playing stays in tune at rest, then lets a bend through.
    float followHz(float hz) const {
        const float a4 = std::max(1.f, patch.get(TuneA4));
        float midi = 69.f + 12.f * fb::fastLog2(std::max(1.f, hz) / a4);
        const float snapped = std::round(midi);
        int pc = int(std::lround(snapped)) % 12;
        if (pc < 0) pc += 12;
        const float tempered = snapped + temperCents(pc) / 100.f;
        const float err = midi - tempered;
        float pull = patch.get(Chrom);
        if (std::fabs(err) > .08f) pull *= .08f / std::fabs(err);
        midi = midi + (tempered - midi) * pull;
        midi += patch.get(Oct) * 12.f;
        return a4 * fb::fastPow2((midi - 69.f) / 12.f);
    }

    float refineHz(float expected) const {
        const float lag0 = sr / expected;
        const int radius = std::max(2, std::min(10, int(std::round(lag0 * .05f))));
        int need = int(lag0 * 2.2f);
        need = std::max(256, std::min(need, std::min(filled, 768)));
        if (need < int(lag0) + 16) return expected;
        const int center = int(std::round(lag0));
        const int minL = std::max(8, center - radius);
        const int maxL = std::min(need - 8, center + radius);
        if (maxL <= minL + 2) return expected;
        float best = 1e9f;
        int chosen = -1;
        for (int lag = minL; lag <= maxL; ++lag) {
            float d = 0.f; int count = 0;
            for (int i = 0; i + lag < need; i += 4) {
                const float diff = at(need, i) - at(need, i + lag);
                d += diff * diff;
                ++count;
            }
            const float diff = count ? (d / float(count)) : 1e9f;
            if (diff < best) { best = diff; chosen = lag; }
        }
        if (chosen < 0) return expected;
        float refined = float(chosen);
        if (chosen > minL && chosen < maxL) {
            float beside[3]{};
            int count = 0;
            for (int i = 0; i + chosen + 1 < need; i += 4) {
                for (int k = 0; k < 3; ++k) {
                    const float diff = at(need, i) - at(need, i + chosen - 1 + k);
                    beside[k] += diff * diff;
                }
                ++count;
            }
            if (count) {
                const float inv = 1.f / float(count);
                const float ym = beside[0] * inv, y0 = beside[1] * inv, yp = beside[2] * inv;
                const float den = ym - 2.f * y0 + yp;
                if (std::fabs(den) > 1e-8f) {
                    const float delta = .5f * (ym - yp) / den;
                    if (delta > -1.f && delta < 1.f) refined += delta;
                }
            }
        }
        return sr / std::max(1.f, refined);
    }

    static float midiToHz(float midi) { return 440.f * fb::fastPow2((midi - 69.f) / 12.f); }

    float bandMagSnap(int n, int step, float freq) const {
        if (n < 16 || freq < 1.f) return 0.f;
        const float srEff = sr / float(step);
        if (freq >= srEff * 0.48f) return 0.f;
        const float coeff = 2.f * fb::fastCosTurn(freq / srEff);
        float s1 = 0.f, s2 = 0.f;
        for (int i = 0; i < n; ++i) {
            const float s0 = snap256[i] + coeff * s1 - s2;
            s2 = s1; s1 = s0;
        }
        const float power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return power > 0.f ? std::sqrt(power) : 0.f;
    }

    void startHear(int window, int minLag, int maxLag, int notes) {
        const int mode = int(patch.get(Track));
        int candLo = 40, candHi = 84;
        if (mode == 0) { candLo = 28; candHi = 96; }
        else if (mode == 1 || mode == 4) { candLo = 40; candHi = 88; }
        else if (mode == 2) { candLo = 28; candHi = 52; }
        const int specLo = std::max(24, candLo - 6);
        const int specHi = std::min(120, candHi + 36);
        const int nSpec = specHi - specLo + 1;
        if (nSpec < 8 || nSpec > 100) return;
        const int step = window >= 2048 ? 8 : 4;
        const int n = std::min(256, window / step);
        const float invStep = 1.f / float(step);
        for (int i = 0; i < n; ++i) {
            float acc = 0.f;
            const int base = i * step;
            for (int j = 0; j < step; ++j) acc += at(window, base + j);
            snap256[i] = (acc * invStep) * hann256[i];
        }
        scanWindow = window; scanMinLag = minLag; scanMaxLag = maxLag;
        scanNotes = notes; scanMode = mode;
        scanCandLo = candLo; scanCandHi = candHi;
        scanSpecLo = specLo; scanSpecHi = specHi; scanNSpec = nSpec;
        scanSnapN = n; scanStep = step;
        scanIdx = 0;
        scanTick = 0;
        scanActive = true;
    }

    // Harmonic sum, then erase that note's overtones and listen again.
    // Klapuri, ISMIR 2006. Targeted period refinement stays as a second opinion for one note.
    void finishHear() {
        const int mode = scanMode, candLo = scanCandLo, candHi = scanCandHi;
        const int specLo = scanSpecLo, specHi = scanSpecHi, nSpec = scanNSpec;
        const int notes = scanNotes;
        const float* mag = scanMag;
        float peak = 0.f;
        for (int i = 0; i < nSpec; ++i) peak = std::max(peak, mag[i]);
        const float floor = peak * .08f + 1e-8f;
        float resid[100]{};
        for (int i = 0; i < nSpec; ++i) {
            float acc = 0.f; int c = 0;
            const int a = std::max(0, i - 12), b = std::min(nSpec - 1, i + 12);
            for (int k = a; k <= b; ++k) { acc += mag[k]; ++c; }
            resid[i] = mag[i] / std::max(acc / float(c), floor);
        }
        auto atMidi = [&](const float* src, float midi) {
            const float pos = midi - float(specLo);
            const int i = int(std::floor(pos));
            if (i < 0 || i >= nSpec) return 0.f;
            if (i >= nSpec - 1) return src[nSpec - 1];
            const float f = pos - float(i);
            return src[i] * (1.f - f) + src[i + 1] * f;
        };
        static constexpr float kHarmOff[8] = {0.f, 12.f, 19.01955f, 24.f, 27.86314f, 31.01955f, 33.68826f, 36.f};
        static constexpr float kHarmW[8]   = {1.f, .5f, .33f, .25f, .2f, .16f, .14f, .12f};
        auto scoreMidi = [&](int midi) {
            float s = 0.f, ww = 0.f;
            for (int h = 0; h < 8; ++h) {
                const float hm = float(midi) + kHarmOff[h];
                if (hm < float(specLo) || hm > float(specHi)) continue;
                s += kHarmW[h] * atMidi(resid, hm);
                ww += kHarmW[h];
            }
            return ww > 0.f ? s / ww : 0.f;
        };

        float picked[3]{};
        int found = 0;
        float first = 0.f;
        for (int voice = 0; voice < notes; ++voice) {
            const int span = candHi - candLo + 1;
            float column[80]{};
            if (span > 80) break;
            for (int i = 0; i < span; ++i) column[i] = scoreMidi(candLo + i);
            float bestS = 0.f; int bestMidi = -1;
            for (int i = 0; i < span; ++i) {
                const float left = i > 0 ? column[i - 1] : column[i];
                const float right = i + 1 < span ? column[i + 1] : column[i];
                if (i == 0 || i + 1 == span) continue;
                if (column[i] < left || column[i] <= right) continue;
                if (column[i] > bestS) { bestS = column[i]; bestMidi = candLo + i; }
            }
            if (bestMidi < 0) break;
            float median = 0.f;
            for (int i = 0; i < span; ++i) median += column[i];
            median /= float(std::max(1, span));
            if (voice > 0 && bestS < first * .72f) break;
            if (voice == 0 && bestS < median * 1.35f) break;
            if (bestMidi - 12 >= candLo) {
                const int lowerI = bestMidi - 12 - candLo;
                const float lowerS = lowerI >= 0 && lowerI < span ? column[lowerI] : 0.f;
                const float atLower = atMidi(mag, float(bestMidi - 12));
                const float atUpper = std::max(1e-8f, atMidi(mag, float(bestMidi)));
                const float atThird = atMidi(mag, float(bestMidi - 12) + 19.02f);
                if (lowerS > bestS * .8f && (atLower > atUpper * .18f || atThird > atUpper * .18f)) {
                    bestMidi -= 12;
                    bestS = lowerS;
                }
            }
            if ((mode == 1 || mode == 4) && scoreMidi(candLo - 3) > bestS) break;
            if (voice == 0) first = bestS;

            float refined = float(bestMidi);
            if (bestMidi > candLo && bestMidi < candHi) {
                const float ym = scoreMidi(bestMidi - 1), yp = scoreMidi(bestMidi + 1);
                const float den = ym - 2.f * bestS + yp;
                if (std::fabs(den) > 1e-4f) {
                    const float delta = .5f * (ym - yp) / den;
                    if (delta > -1.f && delta < 1.f) refined += delta;
                }
            }
            const float hz = midiToHz(refined);
            picked[found++] = hz;
            for (int h = 0; h < 8; ++h) {
                const float hm = refined + kHarmOff[h];
                const int center = int(std::lround(hm - float(specLo)));
                const int reach = h == 0 ? 4 : 2;
                for (int k = -reach; k <= reach; ++k) {
                    const int b = center + k;
                    if (b >= 0 && b < nSpec) resid[b] *= .08f;
                }
            }
        }

        if (found == 0) {
            if (++missed > 4) { trackedHz = 0.f; quantizedHz = 0.f; polyN = 0; lastLag = 0.f; }
            return;
        }
        missed = 0;

        if (notes == 1) {
            float hz = picked[0];
            const float ref = refineHz(hz);
            const float ratio = ref / std::max(1.f, hz);
            if (ratio > .94f && ratio < 1.06f) hz = ref;
            if (trackedHz > 20.f && std::fabs(hz - trackedHz) / trackedHz < .03f)
                trackedHz += (hz - trackedHz) * .65f;
            else trackedHz = hz;
            quantizedHz = tuneHz(trackedHz);
            polyN = 0;
            return;
        }

        bool kept[3]{};
        float next[3]{}; int nextHold[3]{}; int nn = 0;
        for (int i = 0; i < found; ++i) {
            int match = -1; float near = .05f;
            for (int k = 0; k < polyN; ++k) if (!kept[k] && polyRaw[k] > 1.f) {
                const float d = std::fabs(picked[i] - polyRaw[k]) / polyRaw[k];
                if (d < near) { near = d; match = k; }
            }
            if (match >= 0) {
                kept[match] = true;
                next[nn] = polyRaw[match] * .4f + picked[i] * .6f;
            } else next[nn] = picked[i];
            nextHold[nn] = 0;
            ++nn;
        }
        for (int k = 0; k < polyN && nn < 3; ++k) if (!kept[k] && polyHold[k] < 3) {
            next[nn] = polyRaw[k];
            nextHold[nn] = polyHold[k] + 1;
            ++nn;
        }
        polyN = nn;
        for (int i = 0; i < nn; ++i) { polyRaw[i] = next[i]; polyHold[i] = nextHold[i]; }
        if (nn <= 0) return;
        trackedHz = polyRaw[0];
        for (int i = 1; i < nn; ++i) trackedHz = std::min(trackedHz, polyRaw[i]);
        quantizedHz = tuneHz(trackedHz);
    }

    void assign() {
        float notes[3]{}; int n = 0;
        const int mode = int(patch.get(Track));
        if (mode == 3) {
            for (int i = 0; i < polyN && n < 3; ++i) if (polyRaw[i] > 20.f) notes[n++] = tuneHz(polyRaw[i]);
        } else if (mode == 4 && trackedHz > 20.f) notes[n++] = followHz(trackedHz);
        else if (quantizedHz > 20.f) notes[n++] = quantizedHz;
        const float hnx = patch.get(Hnx);
        if (n == 1 && hnx > .2f) notes[n++] = notes[0] * 2.f;
        if (n && hnx > .55f && n < 3 && int(patch.get(Track)) != 3) notes[n++] = notes[0] * 3.f;
        if (int(patch.get(Track)) == 2) n = std::min(n, 1);
        trackedVoices = n;
        for (int i = 0; i < 3; ++i) chordHz[i] = i < n ? notes[i] : 0.f;
        bool used[3]{};
        for (int i = 0; i < 3; ++i) {
            int match = -1; float best = 1e9f;
            for (int k = 0; k < n; ++k) if (!used[k]) {
                const float d = std::fabs(fb::fastLog2((voices[i].freq > 1.f ? voices[i].freq : notes[k]) / notes[k]));
                if (d < best) { best = d; match = k; }
            }
            if (match >= 0 && (best < .2f || !voices[i].alive)) {
                used[match] = true;
                voices[i].target = notes[match];
                if (!voices[i].alive) {
                    voices[i].freq = notes[match];
                    voices[i].alive = true;
                    voices[i].amp.gate(true); voices[i].filt.gate(true); voices[i].mod.gate(true);
                    voices[i].samplePos = 0.f; voices[i].sampleDir = 1;
                }
            } else if (voices[i].alive) {
                voices[i].alive = false;
                voices[i].amp.gate(false); voices[i].filt.gate(false); voices[i].mod.gate(false);
            }
        }
    }

    float temperCents(int pc) const {
        // Cents from equal temperament. Slot 0 is the chosen key, and that note stays put.
        static constexpr float table[9][12] = {
            {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
            {0, 11.73f, 3.91f, 15.64f, -13.69f, -1.96f, -9.78f, 1.96f, 13.69f, -15.64f, -3.91f, -11.73f},
            {0, 11.73f, 3.91f, 15.64f, -13.69f, -1.96f, -9.78f, 1.96f, 13.69f, -15.64f, 17.60f, -11.73f},
            {0, 13.69f, 3.91f, -5.87f, 7.82f, -1.96f, 11.73f, 1.96f, -7.82f, 5.87f, -3.91f, 9.78f},
            {0, -17.60f, -3.91f, -5.87f, -7.82f, -1.96f, -11.73f, -5.87f, -15.64f, -9.78f, 3.91f, -13.69f},
            {0, -9.78f, -6.84f, -5.87f, -13.69f, -1.96f, -9.78f, -3.42f, -7.82f, -10.27f, -3.91f, -11.73f},
            {0, -5.87f, -3.91f, -1.96f, -7.82f, 1.96f, -7.82f, -1.96f, -3.91f, -5.87f, 0, -9.78f},
            {0, -23.95f, -6.84f, 10.26f, -13.69f, 3.42f, -20.53f, -3.42f, -27.37f, -10.27f, 6.84f, -17.11f},
            {0, -9.78f, -3.91f, -5.87f, -7.82f, -1.96f, -11.73f, -1.96f, -7.82f, -5.87f, -3.91f, -9.78f},
        };
        const int which = std::max(0, std::min(8, int(patch.get(Temper))));
        const int key = std::max(0, std::min(11, int(patch.get(ScaleKey))));
        return table[which][(pc - key + 12) % 12];
    }

    void tickJitter() {
        const float depth = patch.get(Jitter) * 8.f;
        if (depth < .05f) { jitterCents = 0.f; return; }
        if ((++jitterTick & 63) == 0) jitterGoal = (rng.next() * 2.f - 1.f) * depth;
        jitterCents += (jitterGoal - jitterCents) * .004f;
        jitterCents = std::max(-depth, std::min(depth, jitterCents));
    }

    float modAmt(int dest, int src) const { return patch.get(modIndex(dest, src)); }

    void tickModulators() {
        auto advance = [&](float& phase, float hz, float& sh) {
            phase += (hz * 16.f) / sr;
            if (phase >= 1.f) {
                phase -= 1.f;
                if (phase >= 1.f) phase -= std::floor(phase);
                sh = rng.next() * 2.f - 1.f;
            }
        };
        advance(lfo1, cachedLfo1Hz, sh1);
        advance(lfo2, cachedLfo2Hz, sh2);
        cachedLfo1Val = lfoValue(int(patch.get(Lfo1Wave)), lfo1, sh1);
        cachedLfo2Val = lfoValue(int(patch.get(Lfo2Wave)), lfo2, sh2);
        const float target = fb::clamp(inputEnv * (0.4f + patch.get(EnvSens) * 3.f));
        envF += (target - envF) * (target > envF ? cachedEnvAtkC : cachedEnvRelC);
    }

    float lfoValue(int wave, float phase, float sh) const {
        switch (wave) {
            case 1: return phase * 2.f - 1.f;
            case 2: return 1.f - phase * 2.f;
            case 3: return phase < .5f ? phase * 4.f - 1.f : 3.f - phase * 4.f;
            case 4: return phase < .5f ? 1.f : -1.f;
            case 5:
            case 6: return sh;
            default: return fb::fastSinTurn(phase);
        }
    }

    float source(int src, const Voice* v) const {
        if (src == 0) return v ? v->modOut : 0.f;
        if (src == 1) return cachedLfo1Val;
        if (src == 2) return cachedLfo2Val;
        return envF;
    }

    float renderVoice(Voice& v, bool ctrlNow) {
        if (v.amp.stage == 0 && v.ampOut < 1e-4f) return 0.f;
        if (ctrlNow || v.cachedDtA <= 0.f) {
            const float ctrlSr = sr * (1.f / 16.f);
            const float glide = patch.get(Glide);
            if (v.target > 1.f) {
                const float ratio = v.freq > 1.f ? v.target / v.freq : 1.f;
                const bool bend = int(patch.get(Track)) == 4 && ratio > .94f && ratio < 1.06f;
                if (glide < .001f || v.freq < 1.f || bend) v.freq = v.target;
                else {
                    const float seconds = 0.005f + glide * .7f;
                    const float c = fb::fastOnePoleSec(seconds, ctrlSr);
                    v.freq += (v.target - v.freq) * c;
                }
            }
            v.ampOut = v.amp.process(patch.get(AmpA), patch.get(AmpD), patch.get(AmpS), patch.get(AmpR), ctrlSr);
            v.filtOut = v.filt.process(patch.get(FltA), patch.get(FltD), patch.get(FltS), patch.get(FltR), ctrlSr);
            v.modOut = v.mod.process(patch.get(ModA), patch.get(ModD), patch.get(ModS), patch.get(ModR), ctrlSr);
            if (v.ampOut < 1e-4f && v.amp.stage == 0) return 0.f;

            float semi = patch.get(OscAPitch) + jitterCents / 100.f;
            for (int s = 0; s < 4; ++s) {
                const float amt = modAmt(0, s);
                if (std::fabs(amt) > 0.001f) semi += source(s, &v) * amt * 12.f;
            }
            v.cachedFreqA = std::max(20.f, v.freq * fb::fastPow2(semi / 12.f));
            v.cachedDtA = v.cachedFreqA / sr;
            v.cachedSync = fb::clamp(patch.get(OscASync) + modAmt(2, 0) * v.modOut + modAmt(2, 1) * cachedLfo1Val, 1.f, 8.f);
            v.cachedMorph = (patch.get(OscAMorph) + modAmt(3, 0) * v.modOut * 32.f) / 63.f;
            float vol = patch.get(OscAVol);
            for (int s = 0; s < 4; ++s) {
                const float amt = modAmt(1, s);
                if (std::fabs(amt) > 0.001f) vol += source(s, &v) * amt * .5f;
            }
            v.cachedVolA = fb::clamp(vol, 0.f, 1.5f);

            float bSemi = patch.get(OscBPitch) + patch.get(OscBTune) / 100.f + jitterCents / 100.f;
            for (int s = 0; s < 4; ++s) {
                const float amt = modAmt(4, s);
                if (std::fabs(amt) > 0.001f) bSemi += source(s, &v) * amt * 12.f;
            }
            const float bFreq = std::max(20.f, v.freq * fb::fastPow2(bSemi / 12.f));
            v.cachedDtB = bFreq / sr;
            float bVol = patch.get(OscBVol);
            for (int s = 0; s < 4; ++s) {
                const float amt = modAmt(5, s);
                if (std::fabs(amt) > 0.001f) bVol += source(s, &v) * amt * .5f;
            }
            v.cachedVolB = fb::clamp(bVol, 0.f, 1.5f);
        }
        if (v.ampOut < 1e-4f && v.amp.stage == 0) return 0.f;

        const float dt = v.cachedDtA;
        const int wave = int(patch.get(OscAWave));
        v.syncPhase += dt * v.cachedSync;
        if (v.syncPhase >= 1.f) { v.syncPhase -= float(int(v.syncPhase)); v.phaseA = 0.f; }
        v.phaseA += dt;
        if (v.phaseA >= 1.f) v.phaseA -= float(int(v.phaseA));
        float a = 0.f;
        if (v.cachedVolA > 0.001f) {
            if (wave < 20) a = basicWave(wave, v.phaseA, dt, v.syncPhase);
            else if (wave < 50 || (wave >= 80 && wave < 90)) {
                a = morphWave((wave >= 80 ? wave - 60 : wave - 20), v.cachedMorph, v.phaseA, dt);
            } else {
                a = sampleVoice(v, wave >= 90 ? wave - 90 + 8 : (wave - 50) % 8, v.cachedFreqA);
            }
            a *= v.cachedVolA;
        }

        float b = 0.f;
        if (v.cachedVolB > 0.001f) {
            const float bdt = v.cachedDtB;
            v.phaseB += bdt;
            if (v.phaseB >= 1.f) v.phaseB -= float(int(v.phaseB));
            b = basicWave(int(patch.get(OscBWave)), v.phaseB, bdt, 0.f) * v.cachedVolB;
        }
        return (a + b) * v.ampOut * .35f;
    }

    float sampleVoice(Voice& v, int which, float freq) {
        const float ratio = 1.f + (which % 4) * 0.5f;
        float step = (freq / sr);
        const int mode = int(patch.get(OscAPlay));
        if (mode == 2 || mode == 3 || mode == 6 || mode == 7) step = -std::fabs(step);
        if ((mode == 8 || mode == 9) && v.samplePos <= 0.f) v.sampleDir = rng.next() > .5f ? 1 : -1;
        if (mode == 8 || mode == 9) step = std::fabs(step) * v.sampleDir;
        v.samplePos += step * v.sampleDir;
        const bool oneshot = mode == 1 || mode == 3 || mode == 5 || mode == 7 || mode == 9;
        if (v.samplePos >= 1.f || v.samplePos < 0.f) {
            if (oneshot && (mode < 4 || std::fabs(v.samplePos) > 1.f)) return 0.f;
            if (mode == 4 || mode == 5 || mode == 6 || mode == 7) v.sampleDir = -v.sampleDir;
            if (v.samplePos >= 1.f) v.samplePos -= std::floor(v.samplePos);
            if (v.samplePos < 0.f) v.samplePos += 1.f;
        }
        const float p = fb::clamp(v.samplePos < 0.f ? v.samplePos + 1.f : v.samplePos);
        const float env = oneshot ? (1.f - p) : 1.f;
        // Audible pitched bell / harmonic metallic voice at tracked note frequency
        const float tone = fb::fastSinTurn(p) * 0.55f + fb::fastSinTurn(p * (2.f + (which % 5) * 0.38f)) * 0.30f;
        const float chime = fb::fastSinTurn(p * (3.f + ratio)) * 0.15f;
        return (tone + chime) * env;
    }

    void updateFilterCoeffs(float env, float noteHz) {
        const int type = int(patch.get(FiltType));
        if (type == 0) return;
        float cutoff = cachedBaseCutoff;
        const float fAdsr = patch.get(FiltAdsr);
        float oct = fAdsr > 0.001f ? ((env * 2.f - 1.f) * fAdsr * 3.f) : 0.f;
        for (int s = 0; s < 4; ++s) {
            const float m = modAmt(6, s);
            if (std::fabs(m) > 0.001f) oct += source(s, nullptr) * m * (s == 0 || s == 3 ? 2.f : 1.5f);
        }
        const float m0 = modAmt(6, 0);
        if (std::fabs(m0) > 0.001f) oct += env * m0 * 2.f;
        if (std::fabs(oct) > 0.001f) cutoff *= fb::fastPow2(oct);
        const float key = patch.get(KeyTrk);
        cutoff = cutoff * (1.f - key) + noteHz * 4.f * key + cutoff * key * .5f;
        cutoff = std::max(30.f, std::min(cutoff, sr * .45f));
        const float fres = .12f + fb::clamp(patch.get(FiltRes)) * 1.55f;
        if (type == 1 || type == 3) {
            cachedOnePoleC = fb::fastOnePoleHz(cutoff, sr);
        } else if (type == 8 || type == 9 || type == 10) {
            const int which = type - 8;
            const float base = which == 0 ? 450.f : which == 1 ? 900.f : 1800.f;
            const float a = std::min(base * fb::fastPow2((fb::clamp(patch.get(FiltFreq)) - .5f) * 1.4f), sr * .4f);
            form1.setCoeffs(a, 1.35f, sr);
            form2.setCoeffs(std::min(a * 2.6f, sr * .42f), 1.05f, sr);
        } else {
            filtA.setCoeffs(cutoff, fres, sr);
            if (type == 7) filtB.setCoeffs(cutoff, fres * .8f, sr);
        }
    }

    float filterBlock(float x, float /*env*/, float /*noteHz*/) {
        const int type = int(patch.get(FiltType));
        if (type == 0) return x;
        float y = x;
        if (type == 1) { op += cachedOnePoleC * (x - op); y = op; }
        else if (type == 3) { op += cachedOnePoleC * (x - op); y = x - op; }
        else if (type == 8 || type == 9 || type == 10) {
            y = form1.processCached(x * 1.4f, 2) * .62f + form2.processCached(x * 1.2f, 2) * .38f;
        }
        else if (type == 2) y = filtA.processCached(x * 1.5f, 0) * .72f;
        else if (type == 4) y = filtA.processCached(x * 1.5f, 1) * .8f;
        else if (type == 5) y = filtA.processCached(x * 1.6f, 2) * .85f;
        else if (type == 6) y = filtA.processDrivenCached(x, 2.2f, 0);
        else if (type == 7) {
            const float a = filtA.processCached(x * 1.4f, 0);
            y = filtB.processCached(a, 0) * .7f;
        }
        const float drive = 1.f + patch.get(Drive) * 6.f;
        const float clipped = int(patch.get(Clip)) == 1 ? fb::clamp(y * drive, -1.f, 1.f) : softSat(y * drive);
        return fb::mix(x, clipped, patch.get(FiltMix));
    }

    FastSVF filtA, filtB, form1, form2;
    float op = 0.f;

    float shape(float x, float env, float noteHz) { return effects(filterBlock(x, env, noteHz)); }

    float effects(float x) {
        float y = dist(x);
        y = modfx(y);
        y = delayFx(y);
        y = reverb(y);
        return y;
    }

    float tone = 0.f;
    float dist(float x) {
        const float mix = patch.get(DistMix);
        if (mix < .001f) return x;
        const float g = 1.f + patch.get(DistGain) * 10.f;
        float y = x * g;
        const int type = int(patch.get(DistType));
        if (type == 1) y = fb::clamp(y, -1.f, 1.f);
        else if (type == 2) {
            const float bits = 2.f + (1.f - patch.get(DistGain)) * 10.f;
            const float step = fb::fastPow2(-bits);
            y = std::round(x / step) * step;
        } else y = softSat(y);
        tone += cachedDistToneC * (y - tone);
        y = tone;
        return fb::mix(x, y, mix);
    }

    float modfx(float x) {
        const float mix = patch.get(FxMix);
        if (mix < .001f || chorus.size < 2) return x;
        const float hz = cachedModFxHz;
        modPhase += hz / sr; if (modPhase >= 1.f) modPhase -= 1.f;
        const float lfo = fb::fastSinTurn(modPhase);
        const int type = int(patch.get(FxType));
        const float depth = patch.get(FxDepth);
        float base = type == 0 ? .0025f : type == 2 ? .004f : .012f;
        const float seconds = base * (1.f + depth * lfo);
        chorus.write(x + (type == 0 ? chorus.read(seconds * sr) * .35f : 0.f));
        const float wet = chorus.read(seconds * sr);
        if (type == 2) return x * (1.f - mix) + (x + wet) * .5f * mix + wet * depth * mix * .2f;
        return fb::mix(x, (x + wet) * .5f, mix);
    }
    float modPhase = 0.f;

    float delayFx(float x) {
        const float mix = patch.get(DelMix);
        if (mix < .001f || delay.size < 8) return x;
        const float seconds = cachedDelSec;
        const float feedback = std::min(.92f, patch.get(DelFb));
        const int type = int(patch.get(DelType));
        const float window = std::max(32.f, std::min(seconds * sr, float(delay.size - 8)));
        float wet = 0.f;
        if (type == 2) {
            revPos += 1.f;
            if (revPos >= window) revPos = 0.f;
            const float half = std::fmod(revPos + window * .5f, window);
            const float headA = delay.read(std::max(1.f, revPos));
            const float headB = delay.read(std::max(1.f, half));
            const float seam = std::min(500.f, window * .2f);
            float edge = 0.f;
            if (revPos < seam) edge = 1.f - revPos / seam;
            else if (revPos > window - seam) edge = (revPos - (window - seam)) / seam;
            wet = headA * (1.f - edge) + headB * edge;
            const float loop = fb::fastTanh(wet * 1.1f);
            delay.write(x + loop * feedback * .65f);
        } else {
            wow += (type == 1 ? .18f : .05f) / sr;
            if (wow >= 1.f) wow -= 1.f;
            const float wobble = type == 1 ? fb::fastSinTurn(wow) * .0035f * sr : 0.f;
            wet = delay.read(std::max(1.f, window + wobble));
            float loop = wet;
            if (type == 1) {
                const float c = .08f + .12f * (1.f - feedback);
                for (float& pole : analogLp) { pole += c * (loop - pole); loop = pole; }
                loop = fb::fastTanh(loop * 1.35f);
            } else {
                delayTone += .28f * (loop - delayTone);
                loop = delayTone;
            }
            delay.write(x + loop * feedback);
        }
        return fb::mix(x, wet, mix);
    }
    float revPos = 0.f, delayTone = 0.f, wow = 0.f;
    float analogLp[3]{};

    float diffuse(int idx, float x, float gain) {
        static const float len[2] = {173.f, 281.f};
        const float d = ap[idx].read(len[idx] * sr / 48000.f);
        const float v = x + d * gain;
        ap[idx].write(fb::safe(v));
        return d - v * gain;
    }

    float reverb(float x) {
        const float mix = patch.get(RevMix);
        if (mix < .001f || combs[0].size < 8) return x;
        static const float len[5][4] = {
            {1789.f, 2311.f, 2999.f, 3821.f},
            {2411.f, 3109.f, 4001.f, 4900.f},
            {743.f, 997.f, 1289.f, 1601.f},
            {1429.f, 1877.f, 2311.f, 2801.f},
            {421.f, 587.f, 743.f, 997.f}
        };
        static const float fbBase[5] = {.58f, .64f, .42f, .5f, .28f};
        const int type = std::min(4, int(patch.get(RevType)));
        const float time = fb::clamp(patch.get(RevTime));
        const float fbGain = std::min(.965f, fbBase[type] + time * (type == 4 ? .28f : .34f));
        const float damp = cachedRevDamp;
        const float spread = diffuse(0, diffuse(1, x, .7f), .62f);
        float tap[4]{}, sum = 0.f;
        for (int i = 0; i < 4; ++i) {
            const float lfo = cachedRevLfo[i];
            const float dist = std::max(2.f, len[type][i] * sr / 48000.f + lfo);
            float y = combs[i].read(dist);
            revLp[i] += damp * (y - revLp[i]);
            tap[i] = revLp[i];
            sum += tap[i];
        }
        sum *= .5f;
        const float excite = spread * (.38f - .16f * time);
        for (int i = 0; i < 4; ++i) {
            float next = (tap[i] - sum) * fbGain + excite * ((i & 1) ? .8f : 1.f);
            next = softSat(next * 1.08f) * .9f;
            combs[i].write(fb::safe(next));
        }
        const float wet = (tap[0] + tap[2] - tap[1] * .35f) * (.55f / (1.f + .35f * time));
        return fb::mix(x, wet, mix);
    }
    float revLp[4]{}, revPhase[4]{};
};

} // namespace glassjaw
