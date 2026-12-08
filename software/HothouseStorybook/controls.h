#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhstorybook {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true;
    bool holdActive = false;
    bool freeze = false;
    bool hasTapTempo = false;
    float tapSeconds = 0.36f;
    bool picked[6]{};
    float pickupFlash = 0.0f, presetFlash = 0.0f, tapFlash = 0.0f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    // 18-parameter, 6-switch, 3-page standardized Hothouse layout:
    // Page 0 (Up):     Main           (Left = Bypass w/ trails, Right = Hold Mod: Stutter / Brake / Drift)
    // Page 1 (Center): Shape          (Left = Tap Tempo,        Right = Freeze Hold)
    // Page 2 (Down):   Tape & Presets (Left = Preset Down,      Right = Preset Up)
    int activeBank() const { return page < 0 ? 0 : (page > 2 ? 2 : page); }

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
        hasTapTempo = false;
        anchor = true;
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.0f;
        holdActive = false;
        freeze = false;
        cancel = false;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        const auto& t = sound.knobs[2];
        Params p;

        // Page 0: Main (Standardized 6-knob Main layout)
        p.sampleRate  = fb::clamp(m[0]);
        p.vhsDecay    = fb::clamp(m[1]);
        p.mix         = fb::clamp(m[2]); // Standard Knob 3 = Mix
        p.filterCut   = fb::clamp(m[3]);
        p.warble      = fb::clamp(m[4]);
        p.level       = fb::clamp(m[5]); // Standard Knob 6 = Level

        // Page 1: Shape
        p.bitDepth    = fb::clamp(s[0]);
        p.resonance   = fb::clamp(s[1]);
        p.vhsMix      = fb::clamp(s[2]);
        p.vhsSpeed    = fb::clamp(s[3]);
        p.microTune   = fb::clamp(s[4]);
        p.delayTime   = fb::clamp(s[5]);

        // Page 2: Tape & Presets
        p.flutter     = fb::clamp(t[0]);
        p.noiseFloor  = fb::clamp(t[1]);
        p.dustLevel   = fb::clamp(t[2]);
        p.preampGain  = fb::clamp(t[3]);
        p.tapeTone    = fb::clamp(t[4]);
        p.stereoWidth = fb::clamp(t[5]);

        // 6 independent per-page toggles
        p.preampMode  = sound.switches[0];
        p.ambMode     = sound.switches[1];
        p.pitchMode   = sound.switches[2];
        p.envMode     = sound.switches[3];
        p.dustAmt     = sound.switches[4];
        p.holdMode    = sound.switches[5];

        p.engaged     = engaged;
        p.holdActive  = holdActive;
        p.freeze      = freeze;
        p.hasTapTempo = hasTapTempo;
        p.tapSeconds  = tapSeconds;
        return p;
    }

    void update(const fb::ControlInput& input, float dt) {
        clockSeconds += dt;
        if (clockSeconds > 100000.0f) {
            clockSeconds -= 100000.0f;
            lastTapSeconds -= 100000.0f;
        }
        pickupFlash = std::max(0.0f, pickupFlash - dt);
        presetFlash = std::max(0.0f, presetFlash - dt);
        tapFlash    = std::max(0.0f, tapFlash - dt);

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                holdActive = false;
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
            holdActive = false;
            freeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0.0f;
                    if (!cancel) {
                        if (page == 0 && i == 1) {
                            holdActive = true;
                        } else if (page == 1 && i == 0) {
                            registerTap();
                        } else if (page == 1 && i == 1) {
                            freeze = true;
                        }
                    }
                } else {
                    holdTime[i] += dt;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (page == 0 && i == 0) {
                        engaged = !engaged;
                    }
                }
                holdTime[i] = 0.0f;
                if (i == 1) {
                    holdActive = false;
                    freeze = false;
                }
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
            if (picked[i]) {
                target = value;
                preset = -1;
                if (bank == 1 && i == 5) hasTapTempo = false;
            }
            previous[i] = value;
        }

        // Middle toggle (toggle-1): per-page switch (switches[bank * 2])
        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2) {
            sound.switches[bank * 2] = input.toggles[1];
            preset = -1;
        }
        previousMid = input.toggles[1];

        // Right toggle (toggle-2): per-page switch (switches[bank * 2 + 1])
        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2) {
            sound.switches[bank * 2 + 1] = input.toggles[2];
            preset = -1;
        }
        previousRight = input.toggles[2];
    }

    float leftLight() const {
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (tapFlash > 0.0f) return 1.0f;
        if (pickupFlash > 0.0f) return 0.6f;
        return engaged ? 1.0f : 0.0f;
    }

    float rightLight() const {
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (holdActive || freeze) return 1.0f;
        return page == presetPage ? 0.45f : (page == 1 ? 0.28f : 0.0f);
    }

private:
    float origin[6]{}, previous[6]{};
    int previousMid = 0, previousRight = 0;
    bool anchor = true, pressed[2]{}, cancel = false;
    float holdTime[2]{};
    float clockSeconds = 0.0f;
    float lastTapSeconds = -10.0f;

    void registerTap() {
        const float delta = clockSeconds - lastTapSeconds;
        lastTapSeconds = clockSeconds;
        tapFlash = 0.14f;
        if (delta >= 0.08f && delta <= 1.50f) {
            tapSeconds = std::min(0.95f, delta);
            hasTapTempo = true;
        }
    }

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

} // namespace hhstorybook
