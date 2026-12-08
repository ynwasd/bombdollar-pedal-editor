#pragma once
#include <algorithm>
#include <cmath>
#include "../GhostReelGuarded/engine.h"
#include "../shared/control-input.h"
#include "presets.h"

namespace hhghostreel {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    ghostreel::Parameters p;
    int page = -1, preset = 0;
    bool delay = true, loop = true, freeze = false;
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
        freeze = false;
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
                freeze = false;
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
            freeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                if (!cancel && page != presetPage && i == 1 && holdTime[1] >= .40f) {
                    freeze = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (holdTime[i] < .40f) {
                        if (i == 0) delay = !delay;
                        else loop = !loop;
                    }
                }
                holdTime[i] = 0;
                if (i == 1) freeze = false;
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
        return page == presetPage || (pickupFlash > 0 ? !delay : delay);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return loop || freeze;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    void sync() {
        p.time       = fb::clamp(sound.knobs[0][0]);
        p.regen      = fb::clamp(sound.knobs[0][1]);
        p.level      = fb::clamp(sound.knobs[0][2]); // Standardized Knob 3 = Loop Mix
        p.filter     = fb::clamp(sound.knobs[0][3]);
        p.length     = fb::clamp(sound.knobs[0][4]);
        outputGain = 0.5f + fb::clamp(sound.knobs[0][5]); // Standardized Knob 6 = Level

        const float sp = fb::clamp(sound.knobs[1][0]);
        const float dn = fb::clamp(sound.knobs[1][1]);
        const float ps = fb::clamp(sound.knobs[1][2]);
        const float rv = fb::clamp(sound.knobs[1][3]);
        p.speed      = std::fabs(sp - .5f) < .02f ? 1.f : std::pow(4.f, 2.f * sp - 1.f);
        p.density    = std::fabs(dn - .4f) < .02f ? 1.f : .25f * std::pow(32.f, dn);
        p.position   = ps <= .01f ? -1.f : ps;
        p.reverse    = rv <= .01f ? -1.f : rv;
        p.reverb     = fb::clamp(sound.knobs[1][4]);
        p.chance     = fb::clamp(sound.knobs[1][5]);
        p.loopFilter = 0.72f;
        p.balance    = .5f;

        p.mode       = sound.switches[0];
        p.filterMode = sound.switches[1];
        p.pitchSet   = sound.switches[2];
        p.crush      = sound.switches[3] == 0 ? 0.f : (sound.switches[3] == 1 ? .35f : .75f);

        p.delay      = delay;
        p.loop       = loop;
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

} // namespace hhghostreel
