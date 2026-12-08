#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhshard {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true;
    bool triggerPulse = false;
    bool holdLoop = false;
    bool freeze = false;
    bool hasTapTempo = false;
    float tapSeconds = 0.5f; // Default 120 BPM
    bool picked[6]{};
    float pickupFlash = 0.0f, presetFlash = 0.0f, triggerFlash = 0.0f, tapFlash = 0.0f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    // 18-parameter, 6-switch, 3-page Hothouse layout:
    // Page 0 (Up):     One-Shot Engine  (Left = Bypass w/ trails, Right = Trigger / Hold Loop)
    // Page 1 (Center): Space & Grit     (Left = Tap Tempo, Right = Freeze Hold)
    // Page 2 (Down):   CV & Presets     (Left = Preset Down, Right = Preset Up)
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
        anchor = true;
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.0f;
        triggerPulse = false;
        holdLoop = false;
        freeze = false;
        cancel = false;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        const auto& t = sound.knobs[2];
        Params p;

        // Page 0: One-Shot Engine
        p.sliceLength = fb::clamp(m[0]);
        p.patternRate = fb::clamp(m[1]);
        p.burstLength = fb::clamp(m[2]);
        p.pitchCurve  = fb::clamp(m[3]);
        p.glitch      = fb::clamp(m[4]);
        p.mix         = fb::clamp(m[5]);

        // Page 1: Space & Grit
        p.delayTime   = fb::clamp(s[0]);
        p.feedback    = fb::clamp(s[1]);
        p.halo        = fb::clamp(s[2]);
        p.filterCut   = fb::clamp(s[3]);
        p.resGrit     = fb::clamp(s[4]);
        p.spread      = fb::clamp(s[5]);

        // Page 2: Eurorack CV Matrix
        p.modRate     = fb::clamp(t[0]);
        p.cvPitch     = fb::clamp(t[1]);
        p.cvFilter    = fb::clamp(t[2]);
        p.cvGlitch    = fb::clamp(t[3]);
        p.envFollow   = fb::clamp(t[4]);
        p.crossMod    = fb::clamp(t[5]);

        // 6 independent per-page toggles
        p.patternMode  = sound.switches[0];
        p.captureMode  = sound.switches[1];
        p.filterType   = sound.switches[2];
        p.routeMode    = sound.switches[3];
        p.modSource    = sound.switches[4];
        p.quantizeMode = sound.switches[5];

        p.engaged      = engaged;
        p.triggerPulse = triggerPulse;
        p.holdLoop     = holdLoop;
        p.freeze       = freeze;
        p.hasTapTempo  = hasTapTempo;
        p.tapSeconds   = tapSeconds;
        return p;
    }

    void update(const fb::ControlInput& input, float dt) {
        clockSeconds += dt;
        if (clockSeconds > 100000.0f) {
            clockSeconds -= 100000.0f;
            lastTapSeconds -= 100000.0f;
        }
        pickupFlash  = std::max(0.0f, pickupFlash - dt);
        presetFlash  = std::max(0.0f, presetFlash - dt);
        triggerFlash = std::max(0.0f, triggerFlash - dt);
        tapFlash     = std::max(0.0f, tapFlash - dt);
        triggerPulse = false;

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                holdLoop = false;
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
            holdLoop = false;
            freeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0.0f;
                    if (!cancel) {
                        if (page == 0 && i == 1) {
                            // Immediate one-shot trigger on Right footswitch press!
                            triggerPulse = true;
                            triggerFlash = 0.16f;
                        } else if (page == 1 && i == 0) {
                            // Tap Tempo on Page 1 Left footswitch
                            registerTap();
                        } else if (page == 1 && i == 1) {
                            // Hold Freeze on Page 1 Right footswitch
                            freeze = true;
                        }
                    }
                } else {
                    holdTime[i] += dt;
                    if (!cancel && page == 0 && i == 1 && holdTime[1] >= 0.25f) {
                        holdLoop = true;
                    }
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
                    holdLoop = false;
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
        if (tapFlash > 0.0f) return 1.0f;
        if (pickupFlash > 0.0f) return 0.6f;
        return engaged ? 1.0f : 0.0f;
    }

    float rightLight() const {
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (freeze || holdLoop || triggerFlash > 0.0f) return 1.0f;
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
        if (delta >= 0.15f && delta <= 2.0f) {
            tapSeconds = delta;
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

} // namespace hhshard
