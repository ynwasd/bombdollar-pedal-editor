#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhcutsequence {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true, freeze = false, reslicePulse = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0, resliceTimer = 0;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    // 18-parameter 3-page layout (like Longspan and Air Debris):
    // Page 0 = Main (6 knobs), Page 1 = Shape (6 knobs), Page 2 = Mod & Presets (6 knobs + footswitch preset stepping)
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
        freeze = false;
        reslicePulse = false;
        resliceTimer = 0;
        cancel = false;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        const auto& t = sound.knobs[2];
        Params p;
        // Page 0: Main
        p.size       = fb::clamp(m[0]);
        p.repeats    = fb::clamp(m[1]);
        p.mix        = fb::clamp(m[2]); // Main Knob 3 = Mix
        p.speed      = fb::clamp(m[3]);
        p.filter     = fb::clamp(m[4]);
        p.level      = fb::clamp(m[5]); // Main Knob 6 = Level

        // Page 1: Shape (Resonance, Delay, Stutter Bipolar Mods)
        p.resonance  = fb::clamp(s[0]);
        p.delayTime  = fb::clamp(s[1]);
        p.delayFb    = fb::clamp(s[2]);
        p.delayMix   = fb::clamp(s[3]);
        p.sizeMod    = fb::clamp(s[4]);
        p.speedMod   = fb::clamp(s[5]);

        // Page 2: Mod & Presets (3 LFO Rates + Filter/Delay/Repeats Bipolar Mods)
        p.lfo1Rate   = fb::clamp(t[0]);
        p.lfo2Rate   = fb::clamp(t[1]);
        p.filterMod  = fb::clamp(t[2]);
        p.lfo3Rate   = fb::clamp(t[3]);
        p.delayMod   = fb::clamp(t[4]);
        p.repMod     = fb::clamp(t[5]);

        p.filterType  = sound.switches[0];
        p.orderSelect = sound.switches[1];
        p.lfo12Wave   = sound.switches[2];
        p.lfo3AndBank = sound.switches[3];
        p.freeze      = freeze;
        p.reslice     = reslicePulse || (resliceTimer > 0.0f);
        return p;
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash  = std::max(0.f, pickupFlash - dt);
        presetFlash  = std::max(0.f, presetFlash - dt);
        resliceTimer = std::max(0.f, resliceTimer - dt);
        reslicePulse = false;

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                freeze = false;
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
            freeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                // Holding Right footswitch >= 0.25s on Main/Shape freezes the current stutter buffer
                if (!cancel && page != presetPage && i == 1 && holdTime[1] >= 0.25f) {
                    freeze = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else if (!freeze) {
                        // Quick tap on Right footswitch triggers an immediate Re-Slice capture
                        reslicePulse = true;
                        resliceTimer = 0.06f;
                    }
                }
                holdTime[i] = 0;
                if (i == 1) freeze = false;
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
                pickupFlash = .14f;
            }
            if (picked[i]) {
                target = value;
                preset = -1;
            }
            previous[i] = value;
        }

        // Middle toggle (toggle-1): shared Filter Type across all 3 pages (switches[0])
        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2) {
            sound.switches[0] = input.toggles[1];
            preset = -1;
        }
        previousMid = input.toggles[1];

        // Right toggle (toggle-2): per-page function (switches[1] on Main, switches[2] on Shape, switches[3] on Mod/Presets)
        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2) {
            sound.switches[1 + bank] = input.toggles[2];
            preset = -1;
        }
        previousRight = input.toggles[2];
    }

    float leftLight() const {
        if (presetFlash > 0) return wrapped ? 1.f : .7f;
        if (pickupFlash > 0) return .6f;
        return engaged ? 1.f : 0.f;
    }

    float rightLight() const {
        if (presetFlash > 0) return wrapped ? 1.f : .7f;
        if (freeze || resliceTimer > 0.0f) return 1.f;
        return page == presetPage ? .45f : (page == 1 ? .28f : 0.f);
    }

private:
    float origin[6]{}, previous[6]{};
    int previousMid = 0, previousRight = 0;
    bool anchor = true, pressed[2]{}, cancel = false;
    float holdTime[2]{};

    void step(int direction) {
        if (browse) {
            browse(direction);
            return;
        }
        const int base = preset >= 0 ? preset : 0;
        const int next = (base + direction + presetCount) % presetCount;
        const bool didWrap = (direction > 0 && next < base) || (direction < 0 && next > base);
        recall(next);
        flashNavigation(didWrap);
    }
};

} // namespace hhcutsequence
