#pragma once
#include <algorithm>
#include <cmath>
#include "../SoftRecall/engine.h"
#include "presets.h"

namespace hhsoftrecall {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    softrecall::Parameters p;
    softrecall::MomentarySwitch left;
    softrecall::LoopSwitch right;
    int page = -1, preset = 0;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    Controls() { left.on = right.on = true; sync(); }

    int soundPage() const { return page == 1 ? 1 : 0; }

    void flashNavigation(bool didWrap) {
        wrapped = didWrap;
        presetFlash = .33f;
    }

    void recall(int index) {
        if (index < 0 || index >= presetCount) return;
        apply(presets[index]);
        preset = index;
    }

    void apply(const Preset& next) {
        sound = next;
        preset = -1;
        anchor = true;
        sync();
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        left.cancel();
        right.cancel();
        right.infinite = false;
        cancel = false;
        sync();
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            const int prevBank = soundPage();
            const bool firstPage = page < 0;
            page = nextPage;
            anchor = anchor || firstPage || prevBank != soundPage();
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                left.cancel();
                right.cancel();
            }
        }

        if (anchor) {
            for (int i = 0; i < 6; ++i) {
                previous[i] = origin[i] = input.knobs[i];
                picked[i] = false;
            }
            for (int i = 0; i < 2; ++i) previousSwitch[i] = input.toggles[i + 1];
            anchor = false;
        }

        if (input.down[0] && input.down[1]) {
            cancel = true;
            left.cancel();
            right.cancel();
        }

        for (int i = 0; i < 2; ++i) {
            if (!cancel && page == presetPage && pressed[i] && !input.down[i]) {
                step(i == 0 ? -1 : 1);
            }
            if (!cancel && page != presetPage) {
                if (i == 0) left.update(input.down[0], dt);
                else right.update(input.down[1], dt);
            }
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;

        const int bank = soundPage();
        for (int i = 0; i < 6; ++i) {
            const float value = input.knobs[i];
            float& target = sound.knobs[bank][i];
            const bool moved = std::fabs(value - origin[i]) >= .015f;
            const bool caught = std::fabs(value - target) <= .018f ||
                (value - target) * (previous[i] - target) <= 0;
            if (!picked[i] && moved && caught) {
                picked[i] = true;
                pickupFlash = .10f;
            }
            if (picked[i] && std::fabs(value - target) >= .002f) target = value;
            previous[i] = value;
        }

        for (int i = 0; i < 2; ++i) {
            const int value = input.toggles[i + 1];
            if (previousSwitch[i] != value && value >= 0 && value <= 2) {
                sound.switches[i] = value; // Dynamics & Voice pool stay accessible on all pages
            }
            previousSwitch[i] = value;
        }

        sync();
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !p.reverb : p.reverb);
    }

    bool rightLight(float clock) const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return p.hold ? std::fmod(clock, .8f) < .4f : p.loop;
    }

    float masterGain() const {
        return .5f + sound.knobs[0][5];
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync() {
        p.fragments = sound.knobs[0][0]; // Standardized Knob 1 = Fragments
        p.sustain   = sound.knobs[0][1]; // Standardized Knob 2 = Sustain
        p.reverbMix = sound.knobs[0][2]; // Standardized Knob 3 = Reverb mix
        p.loopMix   = sound.knobs[0][3];
        p.dream     = sound.knobs[0][4];
        // Main Knob 6 = Level (read via outputGain)

        p.tone      = sound.knobs[1][0];
        p.width     = sound.knobs[1][1];
        p.lowCut    = sound.knobs[1][2];
        p.regen     = sound.knobs[1][3];
        p.wobble    = sound.knobs[1][4];
        p.voices    = sound.knobs[1][5];

        p.dynamics  = sound.switches[0];
        p.pool      = sound.switches[1];
        p.reverb    = left.on;
        p.loop      = right.on;
        p.hold      = right.infinite && right.on;
        p.trails    = true;
        p.mono      = false;
    }

    void step(int direction) {
        if (browse) {
            browse(direction);
            return;
        }
        const int next = preset < 0 ? (direction > 0 ? 0 : presetCount - 1)
                                    : (preset + direction + presetCount) % presetCount;
        flashNavigation(preset >= 0 && (preset + direction < 0 || preset + direction >= presetCount));
        recall(next);
    }
};

} // namespace hhsoftrecall
