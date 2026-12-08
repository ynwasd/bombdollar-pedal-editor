#pragma once
// Cold Archive — Seed 1.2 edition. The same effect as ../ColdArchive (kept unchanged for the
// Seed3), doing the same sound work with less effort so it can fit the Daisy Seed 1.2.
// Shares the original's types and helpers (Params, Loop, modes, soft, hash) by including
// ../ColdArchive/engine.h unchanged; only the processing below is new.
//
// Speed-ups (../ColdArchive/PERFORMANCE.md options 1-5), none of which changes the sound:
//   1. Refract: the patch dice (drop-out / smear) are rolled once per 1,024-sample patch
//      instead of every scuff; the previous sample stays in a register.        identical
//   2. Drift reverb: dead work removed (drift-reverb.h).                          identical
//   3. Drift reverb memory sized to fit (about 95 KB float) in a caller pool, so the
//      firmware can place it in fast on-chip SRAM.                               identical
//   4. Drift reverb in float instead of double.            about -113 dBFS (inaudible)
//   5. Loop heads wrap their position once instead of three times; Drift's level curve
//      (a pow()) is computed when the knob moves, not every sample.               identical
// EngineT<double> keeps the reverb in double: test-native.cpp checks that it matches the
// original bit for bit. Engine (= EngineT<float>) is the edition the pedal and demo run.
//
// Refract style (Part 2 of the October 11 request, for listening only): the browser demo
// can switch to two trade-offs that save more time but change the sound. The firmware
// always uses RefractStyle::Original.
#include "../ColdArchive/engine.h"
#include "drift-reverb.h"

namespace coldarchive12 {
using coldarchive::Params; using coldarchive::Loop; using coldarchive::Speeds; using coldarchive::State;
using coldarchive::Empty; using coldarchive::Recording; using coldarchive::Playing; using coldarchive::Overdub; using coldarchive::Clearing;
using coldarchive::loop1Modes; using coldarchive::loop2Counts; using coldarchive::mode1Index; using coldarchive::mode2Index;
using coldarchive::soft; using coldarchive::hash; using coldarchive::euclid; using coldarchive::seam; using coldarchive::maxSeconds; using coldarchive::outputGain;

enum class RefractStyle : int {
    Original = 0, // as Cold Archive: 1 to 32 scuffs per sample per loop
    Coarse = 1,   // trade-off A (option 6): a quarter of the scuffs, each as strong as four
    Slow = 2,     // trade-off B (option 9): 1 to 16 scuffs, so full Refract wears half as fast
};

// Exact fast paths for fb::wrap (identical results; used only inside the range where that holds).
inline float inLoop(float pos, float n) { return (pos >= 0 && pos < n) ? pos : fb::wrap(pos, n); }
inline float step(float x, float n) {
    if(x >= 0 && x < n) return x;
    if(x < 0 && x >= -n) return x + n;
    if(x >= n && x < 2 * n) return x - n;
    return fb::wrap(x, n);
}
inline float readAt(const Loop& l, const float* b, float v) {
    if(l.len < 2) return 0;
    if(!(v < float(l.len))) v = 0;
    size_t i = size_t(v), j = i + 1;
    if(j >= l.len) j = 0;
    return b[i] + (b[j] - b[i]) * (v - float(i));
}
// sample(pos) * seamGain(pos) with one wrap.
inline float tapAt(const Loop& l, float pos) {
    const float v = inLoop(pos, float(l.len));
    float x = readAt(l, l.work, v);
    if(l.heal > 0) x = x + (readAt(l, l.clean, v) - x) * l.heal;
    const float d = std::min(v, float(l.len) - v);
    return x * std::min(1.f, d / seam);
}
inline float advance(float pos, float speed, float n) { float h = step(pos + speed, n); if(!(h < n)) h = 0; return h; }

template <class Real> class EngineT {
public:
    using Reverb = drift::Plate<Real>;
    // Reverb pool needed at 48 kHz (the plate is built for max(48 kHz, rate)).
    static constexpr size_t kReverbSamples = drift::poolSamples(48000.);
    static size_t reverbSamplesFor(float rate) { return drift::poolSamples(std::max(48000., double(rate))); }
    static size_t samplesFor(float rate) { return size_t(rate * maxSeconds); }
    static size_t memorySamples(float rate) { return samplesFor(rate) * 4; }

    Params p;
    RefractStyle style = RefractStyle::Original;

    // memory: memorySamples(rate) floats (SDRAM on the pedal). reverbPool: reverbSamplesFor(rate) samples.
    void init(float* memory, Real* reverbPool, size_t reverbPoolSize, float rate = 48000) {
        pool = reverbPool; poolSize = reverbPoolSize;
        sr = rate; size_t cap = samplesFor(rate);
        for(int k = 0; k < 2; k++) { loops[k] = Loop{}; loops[k].cap = cap; loops[k].clean = memory + cap * (2 * k); loops[k].work = memory + cap * (2 * k + 1); loops[k].count = 4; wearAcc[k] = 0; }
        double needed = std::max(48000., double(rate));
        if(coreRate < needed) { verb = Reverb(pool, poolSize, needed); coreRate = needed; }
        verb.setSampleRate(rate); configureDrift(); driftSet = p.drift; driftGain = .55f * std::pow(p.drift, 1.5f); verb.clear(); lastL = lastR = 0; mixSmooth[0] = p.mix1; mixSmooth[1] = p.mix2;
    }
    bool reverbReady() const { return verb.ok(); }
    // Fresh start (browser Stop / sample change): rebuild the reverb so its modulation phase restarts too.
    void restart(float* memory) {
        Params saved = p; coreRate = 0; rng = fb::Random{}; tick = 0; init(memory, pool, poolSize, sr); p = saved;
        mixSmooth[0] = p.mix1; mixSmooth[1] = p.mix2; driftSet = p.drift; driftGain = .55f * std::pow(p.drift, 1.5f); configureDrift(); verb.clear(); lastChop = p.chop; lastPlus = p.plus;
    }
    void configureDrift() { // identical to the original's moving-plate setting
        verb.setTimeScale(.01 + 3.99 * .34 * .34); double d = std::min(.9999, .1 + (.1 + .8999 * (.12 + .5 * p.drift))); verb.setDecay(1 - (1 - d) * (1 - d));
        verb.setPreDelay(0); verb.setTankDiffusion(9); verb.setInputFilterLowCutoffPitch(0); verb.setInputFilterHighCutoffPitch(9.2);
        verb.setTankFilterLowCutFrequency(1.5); verb.setTankFilterHighCutFrequency(8.4); verb.setTankModSpeed(1 + 99 * .28 * .28); verb.setTankModDepth(16 * .55); verb.setTankModShape(.5); verb.enableInputDiffusion(true);
    }
    const Loop& loop(int k) const { return loops[k]; }
    void tap(int k) {
        Loop& l = loops[k];
        switch(l.st) { case Empty: case Clearing: l.st = Recording; l.rec = 0; l.len = 0; l.restoring = false; l.gain = 1; break;
            case Recording: finishRecording(l); wearAcc[k] = 0; l.healPhase = 0; l.heal = 0; l.restoring = false; break; case Playing: l.st = Overdub; break; case Overdub: l.st = Playing; break; }
    }
    void clear(int k) { Loop& l = loops[k]; if(l.st == Recording) { l.st = Empty; l.len = 0; l.rec = 0; return; } if(l.st != Empty) l.st = Clearing; }
    void unbend() { for(auto& l : loops) if(l.len > 1 && l.st != Recording && l.healPhase != 2) { l.restoring = true; l.healPhase = 1; l.pass = 0; } }
    void clearAll() {
        rng = fb::Random{}; tick = 0;
        for(int k = 0; k < 2; k++) { Loop& l = loops[k]; l.seqStep = 1; l.gridStep = 0; l.stepClock = 0; l.sliceUsed = l.sliceLength = 0; l.headGain[0] = 1; l.headGain[1] = 0; l.st = Empty; l.len = l.rec = 0; l.gain = 0; l.restoring = false; l.healPhase = 0; l.heal = 0; l.offset = 0; wearAcc[k] = 0; }
        verb.clear(); lastL = lastR = 0;
    }
    int count2() const { return loops[1].count; }

    void process(float inL, float inR, float& outL, float& outR) {
        (void)inR; float x = fb::safe(inL);
        if(++tick >= 48) { tick = 0; if(std::fabs(p.drift - driftSet) > .002f) { driftSet = p.drift; configureDrift(); } }
        for(int k = 0; k < 2; k++) { float t = k ? p.mix2 : p.mix1; mixSmooth[k] += (t - mixSmooth[k]) * .002f; if(std::fabs(t - mixSmooth[k]) < 1e-6f) mixSmooth[k] = t; }
        verb.process(Real(x)); float vl = float(verb.getLeftOutput()), vr = float(verb.getRightOutput());
        { if(p.drift != powFor) { powFor = p.drift; powValue = .55f * std::pow(p.drift, 1.5f); }
          const float t = powValue; driftGain += (t - driftGain) * .002f; if(std::fabs(t - driftGain) < 1e-6f) driftGain = t; } // snap: fully CCW really is off
        vl *= driftGain; vr *= driftGain; if(p.mono) { float m = .5f * (vl + vr); vl = vr = m; }
        float wetIn = x + .5f * (vl + vr), loopOut = 0;
        // Switching Seq/Chop or Normal/Plus moves Loop 2's reader; hand over without a click.
        if(p.chop != lastChop || p.plus != lastPlus) { Loop& l2 = loops[1]; if(p.chop != lastChop) { l2.sliceUsed = l2.sliceLength; if(!p.chop) l2.head[0] = fb::wrap(l2.sliceStart + l2.sliceUsed, float(std::max<size_t>(l2.len, 1))); } l2.jump = true; lastChop = p.chop; lastPlus = p.plus; }
        for(int k = 0; k < 2; k++) {
            Loop& l = loops[k]; float in = (k == 0 ? p.dry1 : p.dry2) ? x : wetIn;
            if(l.st == Recording) { l.clean[l.rec] = l.work[l.rec] = soft(in); if(++l.rec >= l.cap) finishRecording(l); continue; }
            if(l.len < 2 || l.st == Empty) continue;
            float y = k == 0 ? playLoop1(l) : playLoop2(l);
            if(l.jump) { l.offset += l.lastOut - y; l.jump = false; } y += l.offset; l.offset *= .985f; if(std::fabs(l.offset) < 1e-7f) l.offset = 0; l.lastOut = y;
            if(l.st == Overdub) { l.clean[l.w] = soft(l.clean[l.w] + in); l.work[l.w] = soft(l.work[l.w] + in); }
            if(l.healPhase == 0 && p.refract > .001f) wear(l, k);
            if(l.healPhase == 1) { l.heal += 1.f / 2400; if(l.heal >= 1) { l.heal = 1; l.healPhase = 2; l.restore = 0; } }
            if(l.healPhase == 2) { for(int n = 0; n < 64 && l.restore < l.len; n++, l.restore++) l.work[l.restore] = l.clean[l.restore]; if(l.restore >= l.len) { l.healPhase = 0; l.heal = 0; l.restoring = false; } }
            if(++l.w >= l.len) { l.w = 0; l.pass++; }
            float target = l.st == Clearing ? 0.f : 1.f; l.gain += (target - l.gain) * .004f;
            if(l.st == Clearing && l.gain < .0005f) { l.st = Empty; l.len = 0; l.gain = 0; continue; }
            loopOut += y * l.gain * mixSmooth[k];
        }
        float dry = p.killDry ? 0.f : x;
        float L = fb::cleanLevel(dry + vl + loopOut, outputGain), R = fb::cleanLevel(dry + vr + loopOut, outputGain);
        outL = lastL = fb::safe(L); outR = lastR = fb::safe(R);
    }

private:
    Loop loops[2];
    Reverb verb;
    Real* pool = nullptr; size_t poolSize = 0;
    double coreRate = 0;
    float sr = 48000;
    fb::Random rng;
    float lastL = 0, lastR = 0, mixSmooth[2] = {.75f, .75f}, driftSet = -1, driftGain = 0, powFor = -1, powValue = 0;
    unsigned tick = 0, wearAcc[2] = {0, 0};
    bool lastChop = false, lastPlus = false;

    void finishRecording(Loop& l) {
        l.len = std::max<size_t>(l.rec, 2); l.st = Playing; l.w = 0; l.ePos = 0; l.ePass = 0; l.head[0] = l.head[1] = 0; l.pass = 0; l.stepClock = 0; l.sliceUsed = l.sliceLength = 0;
        size_t f = std::min<size_t>(seam, l.len / 4);
        for(size_t i = 0; i < f; i++) { float g = float(i) / float(f); l.clean[i] *= g; l.work[i] *= g; l.clean[l.len - 1 - i] *= g; l.work[l.len - 1 - i] *= g; }
    }
    // Refract's knob sets the decay speed: the erosion head visits 1 to 32 samples per output sample.
    void wear(Loop& l, int k) {
        const float r = p.refract;
        switch(style) {
        case RefractStyle::Original: erodeRun<false>(l, 1 + int(31 * r * r)); break;
        case RefractStyle::Slow: erodeRun<false>(l, 1 + int(15 * r * r)); break;
        case RefractStyle::Coarse: { // same visit budget as Original, spent four at a time
            wearAcc[k] += unsigned(1 + int(31 * r * r));
            const int visits = int(wearAcc[k] >> 2); wearAcc[k] &= 3u;
            if(visits > 0) erodeRun<true>(l, visits);
            break;
        }
        }
    }
    // Refract: each pass of the 1x erosion head wears the working copy a little more. Same visits and
    // per-sample arithmetic as the original erode(); the patch dice are rolled once per patch.
    // Strong = true (trade-off A only): each visit does what four original visits would.
    template <bool Strong> void erodeRun(Loop& l, int steps) {
        const float r = p.refract;
        if(l.len < 4) { for(int n = 0; n < steps; n++) if(++l.ePos >= l.len) { l.ePos = 0; l.ePass++; } return; } // too short to wear (as the original)
        const size_t len = l.len;
        float* const w = l.work;
        size_t i = l.ePos;
        float prevVal = w[i ? i - 1 : len - 1];
        size_t segKey = ~size_t(0); uint32_t segPass = ~0u;
        bool drop = false, smear = false; size_t smearBack = 0;
        fb::Random g = rng; // local copy: same sequence, kept in registers
        uint32_t pass = l.ePass;
        // Trade-off A: four compounded visits folded into one. Original visits use the literal expressions.
        const float dull1 = .02f + .06f * r, keep1 = 1 - .003f * r;
        const float dull = Strong ? 1 - (1 - dull1) * (1 - dull1) * (1 - dull1) * (1 - dull1) : dull1;
        const float keep = Strong ? keep1 * keep1 * keep1 * keep1 : keep1;
        const float grit = Strong ? .024f * r : .012f * r; // four independent grains: twice the spread
        for(int n = 0; n < steps; n++) {
            if((i >> 10) != segKey || pass != segPass) {
                segKey = i >> 10; segPass = pass;
                const uint32_t seg = hash(uint32_t(i >> 10) * 2654435761u ^ (pass * 40503u)); // ~21 ms patches, changing each pass
                drop = float(seg & 0xffff) / 65536.f < .05f * r;
                smear = float((seg >> 16) & 0xffff) / 65536.f < .012f * r;
                smearBack = std::min<size_t>(len - 1, 1 + (seg % 2400));
            }
            float x = w[i];
            if(!Strong) {
                x += (prevVal - x) * (.02f + .06f * r);         // dulling, compounding every pass
                x *= 1 - .003f * r;                              // gradual loss of level
                x += (g.next() - .5f) * .012f * r * std::fabs(x); // grit
            } else {
                x += (prevVal - x) * dull;
                x *= keep;
                x += (g.next() - .5f) * grit * std::fabs(x);
            }
            if(drop | smear) {
                float u = float(i & 1023) / 1024.f, window = 4 * u * (1 - u); window *= window; // soft edges so damage never clicks
                if(drop) { if(!Strong) x *= 1 - .12f * window; else { const float d = 1 - .12f * window; x *= d * d * d * d; } } // drop-outs that deepen
                if(smear) { // smeared fragments
                    size_t back = i + len - smearBack; if(back >= len) back -= len;
                    if(!Strong) x = fb::mix(x, w[back], .25f * window);
                    else { const float s = 1 - .25f * window; x = fb::mix(x, w[back], 1 - s * s * s * s); }
                }
            }
            if(!std::isfinite(x)) x = 0;
            w[i] = x; prevVal = x;
            if(++i >= len) { i = 0; pass++; }
        }
        l.ePos = i; l.ePass = pass; rng = g;
    }
    float playLoop1(Loop& l) {
        const Speeds s = loop1Modes[mode1Index(p.mode1)]; float out = 0; const float sp[2] = {s.a, s.b};
        // Each head fades in and out (about 5 ms) when the knob moves between single and paired positions.
        const float target[2] = {s.b != 0 ? .62f : 1.f, s.b != 0 ? .62f : 0.f};
        for(int k = 0; k < 2; k++) {
            l.headGain[k] += (target[k] - l.headGain[k]) * .004f; if(std::fabs(target[k] - l.headGain[k]) < 1e-6f) l.headGain[k] = target[k];
            float speed = sp[k] != 0 ? sp[k] : sp[0];
            if(k == 1 && sp[1] == 0 && l.headGain[1] < .0005f) { l.head[1] = l.head[0]; continue; }
            float pos = l.head[k]; out += tapAt(l, pos) * l.headGain[k]; l.head[k] = advance(pos, speed, float(l.len));
        }
        return out;
    }
    int pickCount(int idx) { int c = loop2Counts[idx]; if(c == -1) { constexpr int choices[6] = {2, 4, 8, 12, 16, 24}; c = choices[std::min(5, int(rng.next() * 6))]; } if(c == -2) c = 16; return c; }
    float playLoop2(Loop& l) {
        int idx = mode2Index(p.mode2); float len = float(l.len);
        if(!p.chop) { // Seq: speed cycles 50% → 100% → 200%; Plus reverses.
            constexpr float speeds[3] = {.5f, 1, 2};
            if(l.stepClock <= 0) {
                l.count = pickCount(idx); if(loop2Counts[idx] == -2 && l.gridStep % 16 == 0) l.euclidHits = 3 + int(rng.next() * 7);
                bool adv = loop2Counts[idx] != -2 || euclid(l.gridStep % 16, l.euclidHits, 16); if(adv) l.seqStep = (l.seqStep + 1) % 3;
                l.stepLength = loop2Counts[idx] == -2 ? len / 16 : len / float(l.count); l.stepClock += std::max(32.f, l.stepLength); l.gridStep++;
            }
            l.stepClock -= 1; float sp = speeds[l.seqStep] * (p.plus ? -1 : 1), pos = l.head[0]; float out = tapAt(l, pos);
            l.head[0] = advance(pos, sp, len); return out;
        }
        // Chop: N sections in random order; Plus gives each section a random speed and direction.
        if(l.sliceUsed >= l.sliceLength) {
            l.count = pickCount(idx); float start, length;
            if(loop2Counts[idx] == -2) { // Euclidean: uneven sections at the hits of E(k,16)
                if(l.gridStep % 16 == 0) l.euclidHits = 3 + int(rng.next() * 7); int hits[16], n = 0; for(int s = 0; s < 16; s++) if(euclid(s, l.euclidHits, 16)) hits[n++] = s;
                int pick = std::min(n - 1, int(rng.next() * n)); int a = hits[pick], b = pick + 1 < n ? hits[pick + 1] : 16; start = len * a / 16; length = len * (b - a) / 16; l.gridStep++;
            } else { int j = std::min(l.count - 1, int(rng.next() * l.count)); length = len / float(l.count); start = length * j; }
            constexpr float plusSpeeds[5] = {.25f, .5f, 1, 2, 4};
            l.sliceSpeed = p.plus ? plusSpeeds[std::min(4, int(rng.next() * 5))] * (rng.next() < .5f ? -1 : 1) : 1;
            l.sliceStart = start; l.sliceLength = std::max(2.f * seam, length); l.sliceUsed = 0;
        }
        float offset = l.sliceSpeed > 0 ? l.sliceUsed : l.sliceLength - 1 - l.sliceUsed, pos = l.sliceStart + offset;
        float edge = std::min({1.f, l.sliceUsed / seam, (l.sliceLength - l.sliceUsed) / seam});
        l.sliceUsed += std::fabs(l.sliceSpeed);
        const float v = inLoop(pos, len); float x = readAt(l, l.work, v); if(l.heal > 0) x = x + (readAt(l, l.clean, v) - x) * l.heal;
        return x * std::max(0.f, edge);
    }
};
using Engine = EngineT<float>;
} // namespace coldarchive12
