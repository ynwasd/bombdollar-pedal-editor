#pragma once
// Our own model of the public Dancing Plague manual. Not Hangman's code.
#include "controls.h"
#include "../shared/clean-level.h"
#include <cmath>
#include <cstring>

namespace rainrelay {
struct Engine {
    static constexpr int tapeSamples = 30000; // 10 seconds when the clock is at 3 kHz
    float sampleRate = 48000;
    bool motionActive = false;
    float reportedClock = 48000;

    void init(float* left, float* right, float rate) {
        sampleRate = rate > 8000.f ? rate : 48000.f;
        tape[0] = left;
        tape[1] = right;
        if (left) std::fill(left, left + tapeSamples, 0.f);
        if (right) std::fill(right, right + tapeSamples, 0.f);
        pos = 0;
        acc = 0;
        std::memset(held, 0, sizeof(held));
        std::memset(low1, 0, sizeof(low1));
        std::memset(low2, 0, sizeof(low2));
        std::memset(hp, 0, sizeof(hp));
        for (int i = 0; i < 3; ++i) taps[i] = 200;
        motionCount = 0;
        motionPos = 0;
        motionPlay = false;
        wasRecording = false;
        head = 1;
        env = 0;
        warble = 0;
        clockNow = sampleRate;
        primed = false;
    }

    void parameters(const Controls& controls) {
        engaged = controls.engaged;
        program = controls.sound.program;
        if (program < 0 || program > 7) program = 0;
        const float* main = controls.sound.knobs[0];
        const float* shape = controls.sound.knobs[1];
        timeKnob = fb::clamp(main[0]);
        lengthKnob = fb::clamp(main[1]);
        mixKnob = fb::clamp(main[2]);
        tremKnob = fb::clamp(main[3]);
        clockKnob = fb::clamp(main[4]);
        levelKnob = fb::clamp(main[5]);
        filterKnob = fb::clamp(shape[0]);
        swirlKnob = fb::clamp(shape[1]);
        senseKnob = fb::clamp(shape[2]);
        motionDepth = fb::clamp(shape[3]);
        resonance = fb::clamp(shape[4]);
        spanKnob = fb::clamp(shape[5]);
        clockMode = controls.sound.switches[0];
        bypassMode = controls.sound.switches[1];
        extra = controls.sound.switches[2];
        inputMode = controls.sound.switches[3];
        if (controls.randomOctaves()) extra = 0;
        record = controls.record;
        warbleHold = controls.warbleHold;
        playRequest = controls.playMotion();
        if (!primed) {
            const bool trails = bypassMode != 0;
            wetMix = engaged ? mixKnob : (trails ? mixKnob : 0.f);
            dryMix = !engaged && bypassMode != 2 ? 1.f : (1.f - mixKnob);
            primed = true;
        }
    }

    void process(float inL, float inR, float* out) {
        const float full = sampleRate;
        float clockKnobNow = clockKnob;
        if (record) {
            if (motionCount < motionMax && (motionCount == 0 || accGate++ >= int(sampleRate / 100))) {
                motion[motionCount++] = clockKnobNow;
                accGate = 0;
            }
            motionPlay = false;
        } else if (wasRecording && motionCount > 15) {
            motionPlay = true;
            motionPos = 0;
            motionCenter = 0;
            for (int i = 0; i < motionCount; ++i) motionCenter += motion[i];
            motionCenter /= float(motionCount);
        }
        wasRecording = record;
        if (extra == 0) motionPlay = false;
        if (extra == 2 || playRequest) motionPlay = motionCount > 15;
        if (extra == 1 && !playRequest && std::fabs(clockKnob - lastClockKnob) > .04f) motionPlay = false;
        lastClockKnob = clockKnob;
        motionActive = motionPlay && extra != 0;

        float mapped = clockKnobNow;
        if (motionPlay && extra != 0) {
            const float sample = motion[motionPos % motionCount];
            if (++motionHold >= int(sampleRate / 100)) {
                motionHold = 0;
                motionPos = (motionPos + 1) % motionCount;
            }
            mapped = motionCenter + (sample - motionCenter) * motionDepth;
            mapped = fb::clamp(mapped);
        }

        float targetHz = smoothClock(mapped, full);
        if (extra == 0) targetHz = randomClock(full);
        clockNow += (targetHz - clockNow) * .08f;
        if (clockNow < 2500.f) clockNow = 2500.f;
        reportedClock = clockNow;

        acc += clockNow / sampleRate;
        if (acc >= 1.f) {
            acc -= 1.f;
            tick(inL, inR);
        }

        const float depth = tremDepth();
        const float tremHz = tremRate();
        if (tremHz <= 0) tremPhase = 0;
        else tremPhase += tremHz * (clockNow / full) / sampleRate;
        tremPhase -= std::floor(tremPhase);
        float wet[2];
        for (int ch = 0; ch < 2; ++ch) {
            float g = 1.f;
            if (tremHz > 0) {
                float p = tremPhase + ((tremPong() && ch) ? .5f : 0.f);
                const float lfo = .5f + .5f * std::sin(2.f * fb::pi * p);
                g = 1.f - depth * (1.f - lfo);
            }
            const float cutoff = 70.f * std::pow(220.f, filterKnob);
            const float c = 1.f - std::exp(-2.f * fb::pi * std::min(cutoff, sampleRate * .45f) / sampleRate);
            const float x = held[ch] * g;
            low1[ch] += c * (x - low1[ch]);
            low2[ch] += c * (low1[ch] - low2[ch]);
            const float hpc = 1.f - std::exp(-2.f * fb::pi * 25.f / sampleRate);
            hp[ch] += hpc * (low2[ch] - hp[ch]);
            wet[ch] = low2[ch] - hp[ch];
        }

        const bool trails = bypassMode != 0;
        const float wetTarget = engaged ? mixKnob : (trails ? mixKnob : 0.f);
        const float dryTarget = !engaged && bypassMode != 2 ? 1.f : (1.f - mixKnob);
        wetMix += .004f * (wetTarget - wetMix);
        dryMix += .004f * (dryTarget - dryMix);
        const float level = std::pow(10.f, (levelKnob - .5f) * 0.833f); // about -10 dB to +10 dB
        // The guitar clips are quiet, and the listening page starts at half volume.
        // Four times is about +12 dB. The soft ceiling keeps a big wash from cracking.
        const float mixedL = (inL * dryMix + wet[0] * wetMix) * level;
        const float mixedR = (inR * dryMix + wet[1] * wetMix) * level;
        out[0] = fb::cleanLevel(mixedL, 4.f);
        out[1] = fb::cleanLevel(mixedR, 4.f);
    }

private:
    float* tape[2]{};
    int pos = 0;
    float acc = 0, clockNow = 48000;
    float held[2]{}, low1[2]{}, low2[2]{}, hp[2]{};
    float taps[3]{}, env = 0, warble = 0, lfo = 0, tremPhase = 0;
    float pitchPhase[2]{}, head = 1, rainPhase = 0, band[2]{}, svLow[2]{};
    float timeKnob = .4f, lengthKnob = .4f, mixKnob = .5f, tremKnob = .2f, clockKnob = 1, levelKnob = .5f;
    float filterKnob = .7f, swirlKnob = .6f, senseKnob = .6f, motionDepth = 0, resonance = .2f, spanKnob = .4f;
    float wetMix = .5f, dryMix = .5f, lastClockKnob = 1;
    int clockMode = 1, bypassMode = 1, extra = 1, inputMode = 1, program = 4;
    bool engaged = true, record = false, warbleHold = false, playRequest = false, primed = false;
    bool motionPlay = false, wasRecording = false;
    static constexpr int motionMax = 1000;
    float motion[motionMax]{}, motionCenter = .5f;
    int motionCount = 0, motionPos = 0, motionHold = 0, accGate = 0;
    int jumpSamples = 0;
    float jumpHz = 48000;
    fb::Random rng;

    static float logCurve(float t) { return std::log1p(t * 9.f) / std::log(10.f); }
    static float soft(float x) { return x / (1.f + .35f * std::fabs(x)); }

    float read(int ch, float ticks) const {
        if (!tape[ch]) return 0;
        ticks = fb::clamp(ticks, 2.f, float(tapeSamples - 3));
        float p = float(pos) - ticks;
        while (p < 0) p += tapeSamples;
        const int i = int(p) % tapeSamples;
        const int j = (i + 1) % tapeSamples;
        const float f = p - std::floor(p);
        return tape[ch][i] * (1.f - f) + tape[ch][j] * f;
    }

    void write(int ch, float x) {
        if (!tape[ch]) return;
        tape[ch][pos] = fb::safe(soft(x));
    }

    void fractions(float out[3]) const {
        const float t = timeKnob;
        if (program == 0 || program == 1) {
            out[0] = fb::mix(.06f, 1.f, t);
            out[1] = fb::mix(.85f, .18f, t);
            out[2] = program == 1 ? fb::mix(.05f, 1.f, tremKnob) : fb::mix(.04f, .72f, logCurve(t));
        } else if (program == 2 || program == 3) {
            out[0] = fb::mix(.10f, .55f, t * t);
            out[1] = fb::mix(.30f, 1.f, t);
            out[2] = fb::mix(.95f, .12f, logCurve(t));
        } else if (program == 4) {
            out[0] = fb::mix(.08f, .5f, t);
            out[1] = out[0] * 2.f;
            out[2] = 0;
        } else {
            out[0] = fb::mix(.05f, 1.f, t);
            out[1] = 0;
            out[2] = 0;
        }
    }

    bool pingPong() const { return program == 1 || program == 3 || program == 4; }
    bool chorus() const { return program == 0 || program == 2 || program == 5 || program == 6; }
    float swirlAmount() const {
        const float table[] = {1.f, .35f, .65f, 1.f, .35f, .65f, .65f, .25f};
        return table[program];
    }
    float tremDepth() const {
        const float table[] = {.6f, .35f, .35f, .6f, .9f, .6f, 0.f, 0.f};
        return table[program];
    }
    bool tremPong() const { return program == 1 || program == 3 || program == 5; }
    float tremRate() const {
        if (program >= 6) return 0;
        const float knob = program == 1 ? .18f : tremKnob;
        if (knob < .01f) return 0;
        const float period = 8.f * std::pow(.044f / 8.f, knob);
        return 1.f / period;
    }

    float smoothClock(float knob, float full) const {
        if (clockMode == 0) {
            const int step = int((1.f - knob) * 4.999f);
            return full * std::pow(.5f, float(step));
        }
        if (clockMode == 2) {
            const float divs[] = {1.f, .75f, 2.f / 3.f, .5f, 1.f / 3.f, .25f, 1.f / 6.f, .125f, 1.f / 16.f};
            const int step = int((1.f - knob) * 8.999f);
            return full * divs[step];
        }
        if (knob >= .5f) return fb::mix(16000.f, full, (knob - .5f) * 2.f);
        return 3000.f * std::pow(16000.f / 3000.f, knob * 2.f);
    }

    float randomClock(float full) {
        if (--jumpSamples <= 0) {
            const int count = 5 - int(spanKnob * 3.999f);
            const int step = int(rng.next() * float(count));
            jumpHz = full * std::pow(.5f, float(step));
            const float gap = fb::mix(4.f, .08f, clockKnob);
            jumpSamples = int(gap * sampleRate);
        }
        return jumpHz;
    }

    float pitched(int ch, float base, float ratio) {
        if (std::fabs(ratio - 1.f) < .01f) return read(ch, base);
        const float window = std::max(32.f, .03f * clockNow);
        pitchPhase[ch] += (ratio - 1.f) / window;
        pitchPhase[ch] -= std::floor(pitchPhase[ch]);
        const float p2 = pitchPhase[ch] >= .5f ? pitchPhase[ch] - .5f : pitchPhase[ch] + .5f;
        const float w = .5f - .5f * std::cos(2.f * fb::pi * pitchPhase[ch]);
        const float a = read(ch, base + (1.f - pitchPhase[ch]) * window);
        const float b = read(ch, base + (1.f - p2) * window);
        return a * (1.f - w) + b * w;
    }

    float rain(int ch, float base) {
        const float target = std::pow(2.f, tremKnob * 2.f - 1.f);
        head += (target - head) * .002f;
        rainPhase += .15f * (clockNow / sampleRate) / sampleRate * sampleRate / std::max(clockNow, 3000.f);
        rainPhase -= std::floor(rainPhase);
        const float ratio = head * (1.f + .05f * std::sin(2.f * fb::pi * rainPhase));
        const float y = pitched(ch, base, fb::clamp(ratio, .45f, 2.2f));
        const float cutoff = fb::clamp(700.f * std::fabs(ratio), 120.f, clockNow * .4f);
        const float f = fb::clamp(2.f * std::sin(fb::pi * cutoff / std::max(clockNow, 3000.f)), .02f, .85f);
        const float q = 1.f - fb::mix(.2f, .92f, resonance);
        svLow[ch] += f * band[ch];
        const float high = y - svLow[ch] - q * band[ch];
        band[ch] += f * high;
        return fb::mix(y, band[ch], .75f);
    }

    void tick(float inL, float inR) {
        const float follow = std::max(std::fabs(inL), std::fabs(inR));
        const float seconds = follow > env ? .03f : 1.6f;
        env += (follow - env) * std::min(1.f, clockNow / (sampleRate * seconds));
        if (warbleHold) warble = 1.f;
        else warble *= .992f;
        const float touch = fb::mix(1.f, fb::clamp(env * 2.2f), senseKnob);
        const float depth = std::max(swirlKnob * swirlAmount() * touch, warble);
        lfo += (chorus() ? .22f : .55f) / std::max(clockNow, 3000.f);
        lfo -= std::floor(lfo);

        float want[3];
        fractions(want);
        const float maxTicks = float(tapeSamples - 8);
        for (int i = 0; i < 3; ++i) taps[i] += .0015f * (want[i] * maxTicks - taps[i]);

        float feedL = inL, feedR = inR;
        if (inputMode == 1) feedL = feedR = .5f * (inL + inR);
        else if (inputMode == 2) feedR = feedL;
        const float inputGain = engaged ? 1.f : 0.f;
        const float fbGain = lengthKnob < .85f ? lengthKnob * (.92f / .85f)
                                              : .92f + (lengthKnob - .85f) * (1.7f - .92f) / .15f;
        const float grit = fb::clamp((10000.f - clockNow) / 7000.f);
        const float noise = (rng.next() * 2.f - 1.f) * .012f * grit;

        float sum[2]{};
        const float mod = std::sin(2.f * fb::pi * lfo) * depth * .012f * clockNow;
        for (int ch = 0; ch < 2; ++ch) {
            const float side = ch ? mod * -1.f : mod;
            for (int t = 0; t < 3; ++t) {
                if (want[t] < .02f && program != 1) continue;
                float delay = std::max(8.f, taps[t]);
                float sample;
                if (program == 7 && t == 0) sample = rain(ch, delay);
                else if (program == 6 && t == 0) sample = pitched(ch, delay, std::pow(2.f, tremKnob * 2.f - 1.f));
                else if (!chorus()) sample = read(ch, delay + side * 1.4f);
                else sample = fb::mix(read(ch, delay), read(ch, delay + .008f * clockNow + side), .55f * depth);
                const int dest = pingPong() ? (t + ch) & 1 : ch;
                sum[dest] += sample * (t == 2 ? .7f : 1.f);
            }
        }
        // Three taps can land on top of each other. Squeeze the stack so
        // a loud chord stays musical instead of pinning the output.
        auto stack = [](float x) { return x / (1.f + .45f * std::fabs(x)); };
        const float fbScale = bypassMode == 0 && !engaged ? 0.f : fbGain;
        write(0, inputGain * feedL + stack(pingPong() ? sum[1] : sum[0]) * fbScale + noise);
        write(1, inputGain * feedR + stack(pingPong() ? sum[0] : sum[1]) * fbScale + noise);
        held[0] = stack(sum[0]) * .8f;
        held[1] = stack(sum[1]) * .8f;
        pos = (pos + 1) % tapeSamples;
    }
};
}
