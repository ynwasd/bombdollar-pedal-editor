#pragma once
#include "../shared/control-input.h"
#include "presets.h"
#include <algorithm>
#include <cmath>

namespace rainrelay {
struct Controls {
    static constexpr int presetCount = int(sizeof(presets) / sizeof(presets[0]));
    static constexpr int presetPage = 2;
    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    bool warbleHold = false, record = false;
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
        if (sound.program < 0 || sound.program > 7) sound.program = 0;
        preset = -1;
        anchor = true;
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);
        if (page != input.toggles[0]) {
            const int previousBank = soundPage();
            const bool firstPage = page < 0;
            page = input.toggles[0];
            anchor = anchor || firstPage || previousBank != soundPage();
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
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0;
                    savedEngage = engaged;
                } else holdTime[i] += dt;
            } else if (pressed[i] && !cancel) {
                if (page == presetPage) step(i == 0 ? -1 : 1);
                else if (i == 0) engaged = holdTime[0] < .35f ? !savedEngage : savedEngage;
                else if (holdTime[1] < .35f) {
                    if (page == 1) motionToggle = !motionToggle;
                    else {
                        sound.program = (sound.program + 1) % 8;
                        preset = -1;
                    }
                }
            }
            if (!input.down[i]) holdTime[i] = 0;
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;
        const bool live = page != presetPage && !cancel;
        const bool longLeft = live && pressed[0] && holdTime[0] >= .35f;
        if (longLeft) engaged = !savedEngage;
        warbleHold = live && page != 1 && pressed[1] && holdTime[1] >= .35f;
        record = live && page == 1 && pressed[1] && holdTime[1] >= .35f;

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
            if (previousSwitch[i] != value) sound.switches[2 * bank + i] = value;
            previousSwitch[i] = value;
        }
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }
    bool rightLight(bool motionOn, bool randomOn) const {
        if (page == presetPage)
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        return warbleHold || record || motionOn || randomOn || motionToggle;
    }

    bool playMotion() const { return motionToggle || sound.switches[2] == 2; }
    bool randomOctaves() const { return sound.switches[2] == 0 && page >= 0; }

private:
    bool anchor = true, cancel = false, pressed[2]{}, motionToggle = false, savedEngage = true;
    float previous[6]{}, origin[6]{}, holdTime[2]{};
    int previousSwitch[2]{};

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
}
