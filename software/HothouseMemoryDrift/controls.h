#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhmemorydrift {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true;
    bool loopHold = false;
    bool collectLatch = false;
    bool wipePulse = false;
    bool hasTapTempo = false;
    float tapSeconds = 0.45f; // Default ~133 BPM
    bool picked[6]{};
    float pickupFlash = 0.0f, presetFlash = 0.0f, tapFlash = 0.0f, wipeFlash = 0.0f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    // 18-parameter, 6-switch, 3-page Hothouse layout:
    // Page 0 (Up):     Main       (Left = Bypass w/ trails, Right = Tap Tempo / Hold Loop)
    // Page 1 (Center): Memory     (Left = Tap Collect / Hold Wipe, Right = Hold Loop)
    // Page 2 (Down):   Mod/Preset (Left = Preset Down, Right = Preset Up)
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
        collectLatch = false;
        anchor = true;
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.0f;
        loopHold = false;
        wipePulse = false;
        wipeFired = false;
        cancel = false;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        const auto& t = sound.knobs[2];
        Params p;

        // Page 0: Main
        p.size    = fb::clamp(m[0]);
        p.repeats = fb::clamp(m[1]);
        p.mix     = fb::clamp(m[2]);
        p.modify  = fb::clamp(m[3]);
        p.scan    = fb::clamp(m[4]);
        p.level   = fb::clamp(m[5]);

        // Page 1: Memory & Spread
        p.spread      = fb::clamp(s[0]);
        p.memoryDepth = fb::clamp(s[1]);
        p.scanSpeed   = fb::clamp(s[2]);
        p.collectGain = fb::clamp(s[3]);
        p.tone        = fb::clamp(s[4]);
        p.stereoWidth = fb::clamp(s[5]);

        // Page 2: Mod & Texture
        p.modRate   = fb::clamp(t[0]);
        p.modDepth  = fb::clamp(t[1]);
        p.filterRes = fb::clamp(t[2]);
        p.grainFade = fb::clamp(t[3]);
        p.spaceHalo = fb::clamp(t[4]);
        p.duck      = fb::clamp(t[5]);

        // 6 independent per-page switches
        p.modBank     = sound.switches[0];
        p.modSlot     = sound.switches[1];
        p.routeMode   = sound.switches[2];
        p.scanMode    = sound.switches[3];
        p.memLoopMode = sound.switches[4];
        p.spreadMode  = sound.switches[5];

        p.engaged      = engaged;
        p.loopHold     = loopHold;
        p.collectLatch = collectLatch;
        p.wipePulse    = wipePulse;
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
        pickupFlash = std::max(0.0f, pickupFlash - dt);
        presetFlash = std::max(0.0f, presetFlash - dt);
        tapFlash    = std::max(0.0f, tapFlash - dt);
        wipeFlash   = std::max(0.0f, wipeFlash - dt);
        wipePulse   = false;

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                loopHold = false;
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
            loopHold = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0.0f;
                    if (i == 0) wipeFired = false;
                    if (!cancel && page == 1 && i == 1) {
                        loopHold = true;
                    }
                } else {
                    holdTime[i] += dt;
                    if (!cancel && page == 0 && i == 1 && holdTime[1] >= 0.32f) {
                        loopHold = true;
                    }
                    if (!cancel && page == 1 && i == 0 && !wipeFired && holdTime[0] >= 0.90f) {
                        wipePulse = true;
                        wipeFired = true;
                        wipeFlash = 0.40f;
                    }
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (page == 0 && i == 0) {
                        engaged = !engaged;
                    } else if (page == 0 && i == 1) {
                        if (holdTime[1] < 0.32f) {
                            registerTap();
                        }
                    } else if (page == 1 && i == 0) {
                        if (!wipeFired) {
                            collectLatch = !collectLatch;
                            tapFlash = 0.16f;
                        }
                    }
                }
                holdTime[i] = 0.0f;
                if (i == 1) {
                    loopHold = false;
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
                if (bank == 0 && i == 0 && std::fabs(value - target) > 0.002f) {
                    hasTapTempo = false;
                }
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
        if (wipeFlash > 0.0f) return 1.0f;
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (pickupFlash > 0.0f) return 0.6f;
        return engaged ? 1.0f : 0.0f;
    }

    float rightLight() const {
        if (wipeFlash > 0.0f) return 1.0f;
        if (presetFlash > 0.0f) return wrapped ? 1.0f : 0.7f;
        if (loopHold || tapFlash > 0.0f) return 1.0f;
        if (collectLatch || sound.switches[3] == 2) return 0.65f;
        return page == presetPage ? 0.45f : (page == 1 ? 0.28f : 0.0f);
    }

private:
    float origin[6]{}, previous[6]{};
    int previousMid = 0, previousRight = 0;
    bool anchor = true, pressed[2]{}, cancel = false, wipeFired = false;
    float holdTime[2]{};
    float clockSeconds = 0.0f;
    float lastTapSeconds = -10.0f;

    void registerTap() {
        const float delta = clockSeconds - lastTapSeconds;
        lastTapSeconds = clockSeconds;
        tapFlash = 0.14f;
        if (delta >= 0.10f && delta <= 4.0f) {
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

} // namespace hhmemorydrift
