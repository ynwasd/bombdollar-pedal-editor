#pragma once
// Splice Relay pedal layout (Steve's design, October 11, 2026).
// A controls layer over the UNCHANGED Splice Relay engine (../SpliceRelay/engine.h).
// Three toggles pick one of 27 presets; knob 6 is master volume; left foot is
// on/off, right foot overdub (or Freeze / Mute by DIP). See README.md.
#include "../SpliceRelay/controls.h" // splicerelay::Engine, splicerelay::Parameters, splicerelay::Stomp
#include "../shared/control-input.h"

namespace splicerelaypedal {

// One knob's hidden setting: the knob sweeps lo..hi, or, with steps >= 2, picks
// one of `steps` evenly spaced values from lo to hi (knob split into equal zones).
// Values are the engine's normalized P1/P2 (0..1), so every range stays inside
// what the original program already does.
struct Axis {
    float lo = 0, hi = 1;
    int steps = 0;
    float map(float knob) const {
        const float k = fb::clamp(knob);
        if(steps >= 2) {
            const int i = std::min(steps - 1, int(k * steps));
            return lo + (hi - lo) * float(i) / float(steps - 1);
        }
        return lo + (hi - lo) * k;
    }
};

struct Preset {
    const char* name;
    int program; // original program number, 1-16
    Axis p1, p2;
};

constexpr Axis kFull{0, 1, 0};
// P1 values for musical grain pitches: rate = 2^(2a-1).
constexpr float kPitchFifthDown = .2083333f; // -7 semitones
constexpr float kPitchFifthUp = .7916667f;   // +7 semitones

// Index = 9 x left toggle + 3 x middle toggle + right toggle (0 left, 1 middle, 2 right).
// Within each family: the original programs first, then the variations.
inline constexpr Preset kPresets[27] = {
    // Left toggle LEFT: Stretch family
    {"Stretch / buffer", 1, kFull, kFull},
    {"Stretch / pitch", 2, kFull, kFull},
    {"Stretch / grain", 3, kFull, kFull},
    {"Pendulum", 4, kFull, kFull},
    {"Random pendulum", 5, kFull, kFull},
    {"Reverse Swell", 1, {.65f, 1, 0}, {.10f, .45f, 0}},          // long buffer, always scanning backwards
    {"Octave Halo", 2, {kPitchFifthUp, 1, 2}, {.52f, .66f, 0}},  // a fifth or an octave up, slow forward drift
    {"Sub Drift", 2, {0, kPitchFifthDown, 2}, {.34f, .48f, 0}},  // an octave or a fifth down, slow reverse drift
    {"Micro Grains", 3, {0, .12f, 0}, {.5f, 1, 0}},              // 10-33 ms grains, frozen to forward
    // Left toggle MIDDLE: Scrub, Repeat & Shuffle family
    {"Scrub / spread", 6, kFull, kFull},
    {"Scrub / pitch", 7, kFull, kFull},
    {"Beat repeater", 8, kFull, kFull},
    {"Shuffle delay", 14, kFull, kFull},
    {"Shuffler", 15, kFull, kFull},
    {"Shuffle / mask", 16, kFull, kFull},
    {"Octave Scrub", 7, {0, 1, 2}, kFull},                       // exactly an octave down or up
    {"Stutter Gate", 8, {0, .08f, 0}, kFull},                    // 10-89 ms repeat windows
    {"Crumbling Echo", 14, kFull, {.10f, .40f, 0}},              // mostly a clean echo, a little shuffled
    // Left toggle RIGHT: Tape family
    {"Tape / continuous", 9, kFull, kFull},
    {"Tape / octave steps", 10, kFull, kFull},
    {"Two tape heads", 11, kFull, kFull},
    {"Two octave heads", 12, kFull, kFull},
    {"Random tape", 13, kFull, kFull},
    {"Reverse Tape", 10, kFull, {0, .25f, 3}},                   // backwards only: 2x, 1x or half speed
    {"Octave Spread", 12, {.75f, .25f, 2}, {1, 0, 2}},           // head 1 half speed fwd/rev, head 2 double fwd/rev
    {"Tape Chorus", 11, {.7375f, .7475f, 0}, {.7525f, .7625f, 0}}, // heads 0.95-0.99x and 1.01-1.05x
    {"Lazy Tape", 13, kFull, {.02f, .10f, 0}},                   // random speed changes 0.8-4 Hz
};
constexpr int kPresetCount = 27;
constexpr int presetIndex(int left, int middle, int right) { return 9 * left + 3 * middle + right; }

enum RightMode { Overdub = 0, Freeze = 1, Mute = 2 };

struct Controller {
    // Debounce: a toggle combination applies after it has been stable this long,
    // so a toggle passing through its middle position never selects a preset.
    static constexpr float kSettleSeconds = .15f;

    splicerelay::Parameters p;
    splicerelay::Stomp foot[2]; // 0 left: on/off, 1 right: overdub / freeze / mute
    float knobs[6] = {.55f, .67f, .4f, .2f, .8f, .5f};
    int preset = 0, candidate = 0, rightMode = Overdub;
    float settled = 0;
    bool initialized = false;

    Controller() { foot[0].on = true; } // starts engaged (Steve, October 11)

    const Preset& current() const { return kPresets[preset]; }
    float value(int i) const { return knobs[i]; }

    void update(const fb::ControlInput& in, float dt) {
        for(int i = 0; i < 2; i++) foot[i].update(in.down[i], dt);
        const int wanted = presetIndex(std::clamp(in.toggles[0], 0, 2), std::clamp(in.toggles[1], 0, 2), std::clamp(in.toggles[2], 0, 2));
        if(!initialized) { preset = candidate = wanted; settled = 0; }
        else if(wanted != candidate) { candidate = wanted; settled = 0; }
        else if(candidate != preset) { settled += dt; if(settled >= kSettleSeconds) select(candidate); }
        initialized = true;
        // DIP2 Freeze wins over DIP3 Mute when both are on.
        rightMode = in.dips[1] ? Freeze : in.dips[2] ? Mute : Overdub;
        for(int i = 0; i < 6; i++) knobs[i] = fb::clamp(in.knobs[i]);
        const Preset& s = current();
        p.program = s.program - 1;
        p.p1 = s.p1.map(in.dips[0] ? fb::clamp(in.expression) : knobs[0]); // DIP1: expression moves P1
        p.p2 = s.p2.map(knobs[1]);
        p.loop = foot[1].on ? (rightMode == Overdub ? .85f : rightMode == Freeze ? 1.f : 0.f) : knobs[2];
        p.feedback = knobs[3];
        p.mix = knobs[4];
        if(in.dips[3]) { p.tone = knobs[5]; p.level = .5f; } // DIP4: knob 6 is Tone, master at unity
        else { p.tone = .5f; p.level = knobs[5]; }           // knob 6 is master (unity at noon)
        p.trim = 1;                                          // input trim fixed at 0 dB
        p.on = foot[0].on;
    }

    // A preset on a different program erases the engine's memory (as in the original).
    // A latched Freeze would then hold an empty buffer (silence), so it is released.
    void select(int index) {
        if(kPresets[index].program != kPresets[preset].program && rightMode == Freeze) foot[1].on = foot[1].before = false;
        preset = index;
        settled = 0;
    }

    // Browser Stop: forget held footswitches and the right latch; on/off is kept.
    void resetGestures() {
        for(auto& f : foot) { f.previous = false; f.elapsed = 0; }
        foot[1].on = foot[1].before = false;
    }
};

} // namespace splicerelaypedal
