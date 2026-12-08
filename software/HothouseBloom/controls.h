#pragma once
#include <algorithm>
#include <cmath>
#include "../MemoryBloom/engine.h"
#include "presets.h"

namespace hhbloom {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    chaos::Parameters p;
    int page = -1, preset = 0;
    bool engaged = true, freeze = false, slam = false, burst = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    float outputGain = 1.f;
    void (*browse)(int direction) = nullptr;

    Controls() { sync(); }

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
        holdTime[0] = holdTime[1] = 0;
        slam = burst = false;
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
                slam = burst = false;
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
            slam = burst = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                if (!cancel && page != presetPage && holdTime[i] >= .40f) {
                    if (i == 0) slam = true;
                    else burst = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (holdTime[i] < .40f) {
                        if (i == 0) engaged = !engaged;
                        else freeze = !freeze;
                    }
                }
                holdTime[i] = 0;
                if (i == 0) slam = false;
                else burst = false;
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
                if (bank == 0) sound.switches[i] = value;
                else if (i == 0) sound.switches[2] = value;
            }
            previousSwitch[i] = value;
        }

        sync();
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return freeze || burst;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync() {
        p.time      = sound.knobs[0][0];
        p.feedback  = sound.knobs[0][1];
        p.mix       = sound.knobs[0][2]; // Standardized Knob 3 = Mix
        p.grain     = sound.knobs[0][3]; // Reverse span
        p.fuzz      = sound.knobs[0][4];
        outputGain = 0.5f + sound.knobs[0][5]; // Standardized Knob 6 = Level

        p.pitch     = sound.knobs[1][0];
        p.scatter   = sound.knobs[1][1]; // Wobble
        p.stutter   = sound.knobs[1][2]; // Mod rate
        p.tone      = sound.knobs[1][3];
        p.synth     = sound.knobs[1][4]; // Room decay
        p.space     = sound.knobs[1][5]; // Room
        p.spread    = 0.72f;

        p.direction = sound.switches[0];
        p.pattern   = sound.switches[1]; // Smear
        p.routing   = sound.switches[2]; // Room path

        p.on        = engaged;
        p.freeze    = freeze;
        p.slam      = slam;
        p.burst     = burst;
        p.crush     = false;
        p.octaves   = false;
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

} // namespace hhbloom
