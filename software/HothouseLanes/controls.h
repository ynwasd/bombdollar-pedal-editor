#pragma once
#include <algorithm>
#include <cmath>
#include "../Lanes/controls.h"
#include "presets.h"

namespace hhlanes {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    lanes::Parameters p;
    int page = -1, preset = 0;
    int stepIdx = lanes::kSteps / 2, scale = 0, semitones = 0;
    bool glitch = true, freeze = true, lockGlitch = false, lockFreeze = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    float outputGain = 1.f;
    void (*browse)(int direction) = nullptr;

    Controls() { sync(true); }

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
        sync(true);
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0;
        lockGlitch = lockFreeze = false;
        cancel = false;
        sync(false);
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
                lockGlitch = lockFreeze = false;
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
            lockGlitch = lockFreeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                if (!cancel && page != presetPage && holdTime[i] >= .30f) {
                    if (i == 0) lockGlitch = true;
                    else lockFreeze = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        stepPreset(i == 0 ? -1 : 1);
                    } else if (holdTime[i] < .30f) {
                        if (i == 0) glitch = !glitch;
                        else freeze = !freeze;
                    }
                }
                holdTime[i] = 0;
                if (i == 0) lockGlitch = false;
                else lockFreeze = false;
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

        sync(false);
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !glitch : glitch);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return freeze || lockFreeze;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync(bool snapInterval) {
        p.size = fb::clamp(sound.knobs[0][0]);
        p.sustain = fb::clamp(sound.knobs[0][1]);
        p.mix     = fb::clamp(sound.knobs[0][2]); // Standardized Knob 3 = Mix
        p.error   = fb::clamp(sound.knobs[0][3]);
        const float pos = fb::clamp(sound.knobs[0][4]) * (lanes::kSteps - 1);
        if (snapInterval || std::fabs(pos - stepIdx) > .6f) {
            stepIdx = std::max(0, std::min(lanes::kSteps - 1, int(std::lround(pos))));
        }
        scale = std::max(0, std::min(2, sound.switches[0]));
        semitones = lanes::kIntervals[scale][stepIdx];
        p.ratio = std::exp2(semitones / 12.f);
        outputGain = 0.5f + fb::clamp(sound.knobs[0][5]); // Standardized Knob 6 = Level

        p.sensitivity = fb::clamp(sound.knobs[1][0]);
        p.balance     = fb::clamp(sound.knobs[1][1]);
        p.duck        = fb::clamp(sound.knobs[1][2]) * .85f;
        p.pitchMix    = fb::clamp(sound.knobs[1][3]);

        p.errorType = std::max(0, std::min(2, sound.switches[1]));
        p.fade      = 1;
        p.animate   = std::max(0, std::min(2, sound.switches[2]));
        p.halfSpeed = sound.switches[3] == 1;

        p.glitch = glitch;
        p.freeze = freeze;
    }

    void stepPreset(int direction) {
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

} // namespace hhlanes
