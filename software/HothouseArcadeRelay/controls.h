#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hharcaderelay {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true, freeze = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    float tapBpm = 0.0f; // 0 = use Shape Knob 5 Tempo; >0 = tap tempo override
    float sinceTap = 10.0f;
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
        preset = -1;
        anchor = true;
        tapBpm = 0.0f;
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0;
        freeze = false;
        cancel = false;
    }

    float effectiveBpm() const {
        if (tapBpm >= 45.0f) return tapBpm;
        return 45.0f + fb::clamp(sound.knobs[1][4]) * 175.0f;
    }

    Params params() const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];
        Params p;
        p.sampleRate = fb::clamp(m[0]);
        p.bits = fb::clamp(m[1]);
        p.mix = fb::clamp(m[2]);       // Standardized Main Knob 3 = Mix
        p.filter = fb::clamp(m[3]);
        p.stutter = fb::clamp(m[4]);
        p.level = fb::clamp(m[5]);     // Standardized Main Knob 6 = Level

        p.pattern = fb::clamp(s[0]);
        p.seqDepth = fb::clamp(s[1]);
        p.resonance = fb::clamp(s[2]);
        p.drive = fb::clamp(s[3]);
        p.tempoBpm = effectiveBpm();
        p.seqRate = fb::clamp(s[5]);   // Shape Knob 6 = Seq Rate

        p.seqType = sound.switches[0];
        p.playMode = sound.switches[1];
        p.filterMode = sound.switches[2];
        p.stereoMode = sound.switches[3];
        p.freeze = freeze;
        return p;
    }

    void update(const fb::ControlInput& input, float dt) {
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);
        sinceTap = std::min(10.f, sinceTap + dt);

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
                // Holding Right footswitch >= 0.25s freezes the stutter buffer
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
                        // Quick tap on Right footswitch sets Tap Tempo!
                        if (sinceTap >= 0.27f && sinceTap <= 1.35f) {
                            tapBpm = std::max(45.0f, std::min(220.0f, 60.0f / sinceTap));
                        }
                        sinceTap = 0.0f;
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
                pickupFlash = .14f;
            }
            if (picked[i]) {
                target = value;
                if (bank == 1 && i == 4) tapBpm = 0.0f; // turning Tempo knob clears tap override
                preset = -1;
            }
            previous[i] = value;
        }

        if (page != presetPage) {
            for (int i = 0; i < 2; ++i) {
                const int position = input.toggles[i + 1];
                if (position != previousSwitch[i]) {
                    sound.switches[bank * 2 + i] = position;
                    previousSwitch[i] = position;
                    preset = -1;
                }
            }
        }
    }

    float leftLight() const {
        if (presetFlash > 0) return wrapped ? 1.f : .7f;
        if (pickupFlash > 0) return .6f;
        return engaged ? 1.f : 0.f;
    }

    float rightLight() const {
        if (presetFlash > 0) return wrapped ? 1.f : .7f;
        if (freeze) return 1.f;
        return page == presetPage ? .45f : (page == 1 ? .28f : 0.f);
    }

private:
    float origin[6]{}, previous[6]{};
    int previousSwitch[2]{};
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

} // namespace hharcaderelay
