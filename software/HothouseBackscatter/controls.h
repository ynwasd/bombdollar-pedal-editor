#pragma once
#include <algorithm>
#include <cmath>
#include "../Backscatter/engine.h"
#include "presets.h"

namespace hhbackscatter {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    backward::Parameters p;
    backward::Latch foot[2];
    int page = -1, preset = 0;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    Controls() {
        foot[0].on = true;
        sync();
    }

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
        foot[0].down = foot[1].down = false;
        foot[0].held = foot[1].held = 0;
        foot[1].on = false;
        pressed[0] = pressed[1] = false;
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
                foot[0].cancel();
                foot[1].cancel();
                cancel = true;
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
            foot[0].cancel();
            foot[1].cancel();
            cancel = true;
        }

        if (page == presetPage) {
            for (int i = 0; i < 2; ++i) {
                if (!input.down[i] && pressed[i] && !cancel) {
                    step(i == 0 ? -1 : 1);
                }
                pressed[i] = input.down[i];
            }
        } else {
            for (int i = 0; i < 2; ++i) {
                if (!cancel) foot[i].update(input.down[i], dt);
                else {
                    foot[i].down = input.down[i];
                    foot[i].held = 0;
                }
                pressed[i] = input.down[i];
            }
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
        return page == presetPage || (pickupFlash > 0 ? !foot[0].on : foot[0].on);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return foot[1].on;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync() {
        p.time       = sound.knobs[0][0];
        p.clk        = sound.knobs[0][1];
        p.mix        = sound.knobs[0][2]; // Standardized Knob 3 = Mix
        p.loop       = sound.knobs[0][3];
        p.mod        = sound.knobs[0][4];
        p.vol        = sound.knobs[0][5]; // Standardized Knob 6 = Level

        p.hold       = sound.knobs[1][0];
        p.tone       = sound.knobs[1][1];
        p.grit       = sound.knobs[1][2];
        p.spread     = sound.knobs[1][3];
        p.grain      = sound.knobs[1][4];
        p.modRate    = sound.knobs[1][5];

        p.direction  = sound.switches[0];
        p.octave     = sound.switches[1];
        p.spill      = sound.switches[2] != 1; // 0/2 = Trails on, 1 = Hard cut
        p.keepMemory = sound.switches[3] != 0; // 0 = Clear on bypass, 1/2 = Keep

        p.on         = foot[0].on;
        p.holding    = foot[1].on;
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

} // namespace hhbackscatter
