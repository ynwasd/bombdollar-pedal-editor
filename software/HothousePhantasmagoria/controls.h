#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "../Phantasmagoria/engine.h"
#include "../shared/control-input.h"
#include "presets.h"

namespace hhphantasm {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true, freeze = false, accum = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    float outputGain = 1.f;
    void (*browse)(int direction) = nullptr;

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
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0;
        accum = false;
        cancel = false;
    }

    void fillEngine(float k[6], bool sw[4]) const {
        // Main knobs: [0]=Delay time, [1]=Feedback, [2]=Mix (Dry/wet), [3]=Reverb, [4]=Tape depth, [5]=LFO speed
        // Engine expects: k[0]=Delay, k[1]=Feedback, k[2]=Reverb, k[3]=Tape, k[4]=LFO, k[5]=Dry/wet
        k[0] = fb::clamp(sound.knobs[0][0]);
        k[1] = fb::clamp(sound.knobs[0][1]);
        k[2] = fb::clamp(sound.knobs[0][3]);
        k[3] = fb::clamp(sound.knobs[0][4]);
        k[4] = fb::clamp(sound.knobs[1][0]); // LFO speed moved to Shape Knob 1
        k[5] = fb::clamp(sound.knobs[0][2]); // Standardized Knob 3 = Mix

        sw[0] = sound.switches[0] != 0; // Direction: 0=Forward, 1/2=Reverse
        sw[1] = sound.switches[1] != 0; // Smear
        sw[2] = sound.switches[2] != 0; // Erosion
        sw[3] = sound.switches[3] != 0; // Freeze evolution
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
                accum = false;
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
            accum = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                if (!cancel && page != presetPage && i == 1 && freeze && holdTime[1] >= .30f) {
                    accum = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else if (holdTime[1] < .30f || !accum) {
                        freeze = !freeze;
                        if (!freeze) accum = false;
                    }
                }
                holdTime[i] = 0;
                if (i == 1) accum = false;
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
                sound.switches[2 * bank + i] = value;
            }
            previousSwitch[i] = value;
        }

        outputGain = 0.5f + sound.knobs[0][5]; // Standardized Knob 6 = Level (0.5 = unity)
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return freeze || accum;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void step(int direction) {
        if (browse) {
            browse(direction);
            return;
        }
        const int next = preset < 0 ? 0 : (preset + direction + presetCount) % presetCount;
        const bool didWrap = preset >= 0 && ((direction > 0 && next == 0) || (direction < 0 && next == presetCount - 1));
        recall(next);
        flashNavigation(didWrap);
    }
};

} // namespace hhphantasm
