#pragma once
#include <algorithm>
#include <cmath>
#include "../ColdArchiveSeed12/engine.h"
#include "../shared/control-input.h"
#include "presets.h"

namespace hhcoldarchive {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;
    static constexpr float holdToClear = 2.f;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0;
    bool wrapped = false;
    float outputGain = 1.f;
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
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        cleared[0] = cleared[1] = false;
        holdTime[0] = holdTime[1] = 0;
        chord = false;
        cancel = false;
    }

    template <class Engine>
    void syncEngine(Engine& engine) {
        auto& p = engine.p;
        p.mode1   = fb::clamp(sound.knobs[0][0]); // Loop 1 mode
        p.mode2   = fb::clamp(sound.knobs[0][1]); // Loop 2 mode
        p.drift   = fb::clamp(sound.knobs[0][2]); // Standardized Knob 3 = Drift Mix
        p.mix1    = fb::clamp(sound.knobs[0][3]);
        p.refract = fb::clamp(sound.knobs[0][4]);
        outputGain = 0.5f + sound.knobs[0][5];    // Standardized Knob 6 = Level (0.5 = unity)

        p.mix2    = fb::clamp(sound.knobs[1][0]);

        p.chop    = sound.switches[0] != 0;
        p.plus    = sound.switches[1] != 0;
        p.dry1    = sound.switches[2] != 1; // 0 = L1 Dry + L2 Wet, 1 = Both Wet, 2 = Both Dry
        p.dry2    = sound.switches[2] == 2;
        p.killDry = sound.switches[3] == 1;
        p.mono    = sound.switches[3] == 2;
    }

    template <class Engine>
    void update(const fb::ControlInput& input, float dt, Engine& engine) {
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
            if (!chord && !cancel && page != presetPage) {
                engine.unbend();
            }
            chord = true;
            cancel = true;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0;
                    cleared[i] = false;
                } else {
                    holdTime[i] += dt;
                }
                if (!chord && !cancel && !cleared[i] && page != presetPage && holdTime[i] >= holdToClear) {
                    engine.clear(i);
                    cleared[i] = true;
                }
            } else if (pressed[i]) {
                if (!chord && !cancel && !cleared[i]) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else {
                        engine.tap(i);
                    }
                }
                holdTime[i] = 0;
                cleared[i] = false;
            }
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) {
            chord = false;
            cancel = false;
        }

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

        syncEngine(engine);
    }

    bool leftLight(const coldarchive::Loop& loop1, unsigned elapsedSamples) const {
        if (page == presetPage) return true;
        const bool base = loopLed(loop1, elapsedSamples);
        return pickupFlash > 0 ? !base : base;
    }

    bool rightLight(const coldarchive::Loop& loop2, unsigned elapsedSamples) const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return loopLed(loop2, elapsedSamples);
    }

  private:
    bool anchor = true, chord = false, cancel = false, pressed[2]{}, cleared[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

    static bool loopLed(const coldarchive::Loop& l, unsigned elapsedSamples) {
        if (l.st == coldarchive::Recording || l.st == coldarchive::Overdub) {
            return ((elapsedSamples / 4800) % 2) != 0;
        }
        return l.st == coldarchive::Playing;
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

} // namespace hhcoldarchive
