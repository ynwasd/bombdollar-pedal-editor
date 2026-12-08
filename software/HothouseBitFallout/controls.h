#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhbitfallout {

struct Controls {
    static constexpr int presetCount = int(sizeof(presets) / sizeof(presets[0]));
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true;
    bool chaosLatch = false;
    bool chaosHold = false;
    int tableOffset = 0;
    bool picked[6]{};
    float pickupFlash = 0.0f, presetFlash = 0.0f, chaosFlash = 0.0f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    // 18-parameter, 6-switch, 3-page Hothouse layout:
    // Page 0 (Up):     Main (Rate, Bits, Mix, Table, Gain, Level)
    //                  Left = Bypass, Right = Tap Latch Chaos / Hold Momentary Chaos
    // Page 1 (Center): Shape (Tone, Filter, Res, Morph, Gate, Spread)
    //                  Left = Bypass, Right = Tap Table +1 / Hold Momentary Chaos
    // Page 2 (Down):   Mod & Presets (Mod Rate, Rate±, Table±, Bits±, Filter±, Env±)
    //                  Left = Preset Down, Right = Preset Up
    int activeBank() const { return page < 0 ? 0 : (page > 2 ? 2 : page); }

    bool chaosActive() const { return chaosLatch || chaosHold; }

    void flashNavigation(bool didWrap) {
        wrapped = didWrap;
        presetFlash = 0.33f;
    }

    void recall(int index) {
        if (index < 0 || index >= presetCount) return;
        apply(presets[index]);
        preset = index;
    }

    void apply(const Preset& next) {
        sound = next;
        preset = -1;
        tableOffset = 0;
        chaosLatch = false;
        chaosHold = false;
        anchor = true;
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.0f;
        chaosHold = false;
        cancel = false;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        const auto& t = sound.knobs[2];
        Params p;

        // Page 0: Main (Standardized 6-knob layout)
        p.sampleRate = fb::clamp(m[0]);
        p.bitDepth   = fb::clamp(m[1]);
        p.mix        = fb::clamp(m[2]);
        p.waveTable  = fb::clamp(m[3]);
        p.gain       = fb::clamp(m[4]);
        p.level      = fb::clamp(m[5]);

        // Page 1: Shape
        p.tone       = fb::clamp(s[0]);
        p.filterCut  = fb::clamp(s[1]);
        p.filterRes  = fb::clamp(s[2]);
        p.morph      = fb::clamp(s[3]);
        p.gate       = fb::clamp(s[4]);
        p.spread     = fb::clamp(s[5]);

        // Page 2: Mod / CV
        p.modRate    = fb::clamp(t[0]);
        p.modToRate  = fb::clamp(t[1]);
        p.modToTable = fb::clamp(t[2]);
        p.modToBits  = fb::clamp(t[3]);
        p.modToFilt  = fb::clamp(t[4]);
        p.envDepth   = fb::clamp(t[5]);

        // 6 independent per-page toggles
        p.bitMode     = sound.switches[0];
        p.bitOrder    = sound.switches[1];
        p.toneMode    = sound.switches[2];
        p.mixSource   = sound.switches[3];
        p.modShape    = sound.switches[4];
        p.chaosTarget = sound.switches[5];

        p.engaged     = engaged;
        p.chaosActive = chaosActive();
        p.tableOffset = tableOffset;
        return p;
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash = std::max(0.0f, pickupFlash - dt);
        presetFlash = std::max(0.0f, presetFlash - dt);
        chaosFlash  = std::max(0.0f, chaosFlash - dt);

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                chaosHold = false;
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
            chaosHold = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0.0f;
                    savedChaosLatch = chaosLatch;
                } else {
                    holdTime[i] += dt;
                    if (!cancel && page != presetPage && i == 1 && holdTime[1] >= 0.35f) {
                        chaosHold = true;
                    }
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else if (holdTime[1] < 0.35f) {
                        if (page == 0) {
                            chaosLatch = !savedChaosLatch;
                            chaosFlash = 0.16f;
                        } else if (page == 1) {
                            tableOffset = (tableOffset + 1) % kTableCount;
                            chaosFlash = 0.14f;
                            preset = -1;
                        }
                    }
                }
                holdTime[i] = 0.0f;
                if (i == 1) chaosHold = false;
            }
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;

        // Soft-takeover (catch-up) on all 6 knobs for the active page
        for (int i = 0; i < 6; ++i) {
            const float value = input.knobs[i];
            float& target = sound.knobs[bank][i];
            const bool moved = std::fabs(value - origin[i]) >= 0.015f;
            const bool caught = std::fabs(value - target) <= 0.018f ||
                (value - target) * (previous[i] - target) <= 0.0f;
            if (!picked[i] && moved && caught) {
                picked[i] = true;
                pickupFlash = 0.14f;
            }
            if (picked[i] && std::fabs(value - target) >= 0.002f) {
                target = value;
                if (bank == 0 && i == 3) tableOffset = 0;
                preset = -1;
            }
            previous[i] = value;
        }

        // Middle toggle (toggle-1): per-page function (switches[bank * 2])
        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2) {
            sound.switches[bank * 2] = input.toggles[1];
            preset = -1;
        }
        previousMid = input.toggles[1];

        // Right toggle (toggle-2): per-page function (switches[bank * 2 + 1])
        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2) {
            sound.switches[bank * 2 + 1] = input.toggles[2];
            preset = -1;
        }
        previousRight = input.toggles[2];
    }

    float leftLight() const {
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (pickupFlash > 0.0f) return engaged ? 0.35f : 0.75f;
        return engaged ? 1.0f : 0.0f;
    }

    float rightLight() const {
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (chaosActive() || chaosFlash > 0.0f) return 1.0f;
        return page == presetPage ? 0.45f : (page == 1 ? 0.25f : 0.0f);
    }

private:
    float origin[6]{}, previous[6]{};
    int previousMid = 0, previousRight = 0;
    bool anchor = true, pressed[2]{}, cancel = false, savedChaosLatch = false;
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

} // namespace hhbitfallout
