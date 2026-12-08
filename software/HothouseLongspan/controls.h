#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "presets.h"

namespace hhlongspan {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true, freezeLatch = false, freezeMomentary = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    int activeBank() const { return page < 0 ? 0 : (page > 2 ? 2 : page); }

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
        freezeMomentary = false;
        cancel = false;
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                freezeMomentary = false;
            }
        }

        const int bank = activeBank();
        if (anchor) {
            for (int i = 0; i < 6; ++i) {
                previous[i] = origin[i] = input.knobs[i];
                picked[i] = false;
            }
            previousMid = input.toggles[1];
            previousRight = input.toggles[2];
            anchor = false;
        }

        if (input.down[0] && input.down[1]) {
            cancel = true;
            freezeMomentary = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0;
                    if (!cancel && page != presetPage && i == 1 && !freezeLatch) freezeMomentary = true;
                } else {
                    holdTime[i] += dt;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else {
                        if (freezeMomentary) {
                            if (holdTime[1] < .35f) freezeLatch = true;
                            freezeMomentary = false;
                        } else {
                            freezeLatch = !freezeLatch;
                        }
                    }
                }
                holdTime[i] = 0;
                if (i == 1) freezeMomentary = false;
            }
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;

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

        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2) {
            sound.switches[0] = input.toggles[1];
            sound.knobs[2][1] = input.toggles[1] > 0 ? 1.f : 0.f;
        }
        previousMid = input.toggles[1];

        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2) {
            if (bank == 0) {
                sound.switches[1] = input.toggles[2];
                sound.knobs[2][2] = input.toggles[2] == 1 ? 0.f : 1.f;
            } else if (bank == 1) {
                sound.switches[2] = input.toggles[2];
                sound.knobs[2][4] = input.toggles[2] > 0 ? 1.f : 0.f;
            } else {
                sound.switches[3] = input.toggles[2];
            }
        }
        previousRight = input.toggles[2];
    }

    void fillParameters(float* out18) const {
        // 0=Dry, 1=Wet, 2=Size, 3=Decay, 4=Pre-delay, 5=Diffusion,
        // 6..11=Tone & Mod, 12..17=Fine
        out18[0]  = sound.knobs[0][5]; // Dry (Knob 6)
        out18[1]  = sound.knobs[0][2]; // Wet (Knob 3 = Mix)
        out18[2]  = sound.knobs[0][0]; // Size
        out18[3]  = sound.knobs[0][1]; // Decay
        out18[4]  = sound.knobs[0][3]; // Pre-delay
        out18[5]  = sound.knobs[0][4]; // Diffusion

        out18[6]  = sound.knobs[1][0];
        out18[7]  = sound.knobs[1][1];
        out18[8]  = sound.knobs[1][2];
        out18[9]  = sound.knobs[1][3];
        out18[10] = sound.knobs[1][4];
        out18[11] = sound.knobs[1][5];

        out18[12] = sound.knobs[2][0];
        out18[13] = sound.knobs[2][1];
        out18[14] = sound.knobs[2][2];
        out18[15] = sound.knobs[2][3];
        out18[16] = sound.knobs[2][4];
        out18[17] = sound.knobs[2][5];
    }

    bool frozen() const { return freezeLatch || freezeMomentary; }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return frozen() || sound.knobs[2][5] > .5f;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousMid = 0, previousRight = 0;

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

} // namespace hhlongspan
