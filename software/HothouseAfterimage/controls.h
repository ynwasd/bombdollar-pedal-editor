#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhafterimage {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    Parameters p;
    int page = -1, preset = 0;
    bool engaged = true, gesture = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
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
        gesture = false;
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
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) cancel = true;
        }

        if (anchor) {
            for (int i = 0; i < 6; ++i) {
                previous[i] = origin[i] = input.knobs[i];
                picked[i] = false;
            }
            for (int i = 0; i < 2; ++i) previousSwitch[i] = input.toggles[i + 1];
            anchor = false;
        }

        if (input.down[0] && input.down[1]) cancel = true;

        for (int i = 0; i < 2; ++i) {
            if (!input.down[i] && pressed[i] && !cancel) {
                if (page == presetPage) {
                    step(i == 0 ? -1 : 1);
                } else if (i == 0) {
                    engaged = !engaged;
                } else {
                    gesture = !gesture;
                }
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

        sync();
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return gesture;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync() {
        p.diffTime  = sound.knobs[0][0]; // Standardized Knob 1 = Time
        p.diffFb    = sound.knobs[0][1]; // Standardized Knob 2 = Feedback
        p.mix       = sound.knobs[0][2]; // Standardized Knob 3 = Mix
        p.character = sound.knobs[0][3];
        p.movement  = sound.knobs[0][4];
        p.level     = sound.knobs[0][5]; // Standardized Knob 6 = Level

        p.moveSpeed = sound.knobs[1][0];
        p.diffusion = sound.knobs[1][1];
        p.texture   = sound.knobs[1][2];
        p.drift     = sound.knobs[1][3];
        p.sweeten   = sound.knobs[1][4];
        p.tilt      = sound.knobs[1][5];

        p.charMode  = sound.switches[0];
        p.moveMode  = sound.switches[1];
        p.diffMode  = sound.switches[2];
        p.texMode   = sound.switches[3];
        p.on        = engaged;
        p.gesture   = gesture;
    }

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

} // namespace hhafterimage
