#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "presets.h"

namespace airdebris {

struct Parameters {
    // Page 0: Main
    float density = .62f;
    float size = .45f;
    float position = .38f;
    float scatter = .48f;
    float octave = .50f;
    float mix = .54f;
    // Page 1: Shape
    float length = .50f;
    float reverb = .36f;
    float filter = .50f;
    float drift = .18f;
    float failure = .00f;
    float direction = .25f;
    // Page 2: Fine / Presets
    float stability = .85f;
    float shape = .50f;
    float shift = .50f;
    float width = .82f;
    float decay = .52f;
    float input = .50f;
    // Global & page switches
    int mode = 0;       // 0=Freeze, 1=Follow, 2=Note
    int timing = 0;     // 0=Straight, 1=Dotted, 2=Tap tempo
    int filterType = 0; // 0=2-Pole Classic, 1=4-Pole Syrupy, 2=Formant Vowel
    int reverbType = 0; // 0=Early Digital, 1=Saturated Bloom, 2=Dark Hall
    // Runtime performance state
    bool engaged = true;
    bool altFreeze = false;
    float tapIntervalSeconds = .5f; // Default 120 BPM (0.5 s quarter note)
    bool hasTapTempo = false;
};

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    Parameters p;
    int page = -1, preset = 0;
    bool engaged = true, altLatch = false, altMomentary = false;
    bool picked[6]{};
    float pickupFlash = 0, presetFlash = 0, tapFlash = 0;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    int activeBank() const {
        return page < 0 ? 0 : (page > 2 ? 2 : page);
    }

    bool tapTempoActive() const {
        return activeBank() != presetPage && sound.switches[1] == 2;
    }

    int rightSwitchIndex(int bank) const {
        return 1 + (bank < 0 ? 0 : (bank > 2 ? 2 : bank));
    }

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
        syncParameters();
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0;
        altMomentary = false;
        cancel = false;
        syncParameters();
    }

    void update(const fb::ControlInput& input, float dt) {
        clockSeconds += dt;
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);
        tapFlash = std::max(0.f, tapFlash - dt);

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            const bool firstPage = page < 0;
            page = nextPage;
            anchor = anchor || firstPage || true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                altMomentary = false;
            }
        }

        const int bank = activeBank();
        if (anchor) {
            for (int i = 0; i < 6; ++i) {
                previous[i] = origin[i] = input.knobs[i];
                picked[i] = false;
            }
            previousModeSwitch = input.toggles[1];
            previousRightSwitch = input.toggles[2];
            anchor = false;
        }

        if (input.down[0] && input.down[1]) {
            cancel = true;
            altMomentary = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0;
                    if (!cancel && page != presetPage && i == 1) {
                        if (tapTempoActive()) {
                            registerTap();
                        } else if (!altLatch) {
                            altMomentary = true;
                        }
                    }
                } else {
                    holdTime[i] += dt;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else if (!tapTempoActive()) {
                        if (altMomentary) {
                            if (holdTime[1] < .35f) {
                                altLatch = true;
                            }
                            altMomentary = false;
                        } else {
                            altLatch = !altLatch;
                        }
                    }
                }
                holdTime[i] = 0;
                if (i == 1) altMomentary = false;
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
                pickupFlash = .10f;
            }
            if (picked[i] && std::fabs(value - target) >= .002f) target = value;
            previous[i] = value;
        }

        const int modeVal = input.toggles[1];
        if (previousModeSwitch != modeVal && modeVal >= 0 && modeVal <= 2) {
            sound.switches[0] = modeVal;
        }
        previousModeSwitch = modeVal;

        const int rightVal = input.toggles[2];
        if (previousRightSwitch != rightVal && rightVal >= 0 && rightVal <= 2) {
            sound.switches[rightSwitchIndex(bank)] = rightVal;
        }
        previousRightSwitch = rightVal;

        syncParameters();
    }

    bool altActive() const {
        return altLatch || altMomentary;
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        if (tapFlash > 0) return true;
        return altActive();
    }

    int tapBpm() const {
        return int(std::round(60.f / std::max(.15f, std::min(1.5f, tapIntervalSeconds))));
    }

    int tapSubdivisionIndex() const {
        return std::max(0, std::min(5, int(sound.knobs[0][1] * 5.99f)));
    }

    float tapGrainRateMs() const {
        static constexpr float mults[6] = {4.f, 2.f, 1.f, .5f, .25f, .125f};
        return std::max(10.f, std::min(700.f, tapIntervalSeconds * mults[tapSubdivisionIndex()] * 1000.f));
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousModeSwitch = 0, previousRightSwitch = 0;
    float clockSeconds = 0, lastTapTime = -10.f, tapIntervalSeconds = .5f;
    bool hasTap = false;

    void registerTap() {
        const float delta = clockSeconds - lastTapTime;
        if (delta >= .15f && delta <= 1.8f) {
            tapIntervalSeconds = hasTap ? (.7f * tapIntervalSeconds + .3f * delta) : delta;
            hasTap = true;
        }
        lastTapTime = clockSeconds;
        tapFlash = .12f;
    }

    void syncParameters() {
        p.size      = sound.knobs[0][0]; // Standardized Knob 1 = Size
        p.density   = sound.knobs[0][1]; // Standardized Knob 2 = Density
        p.mix       = sound.knobs[0][2]; // Standardized Knob 3 = Mix
        p.position  = sound.knobs[0][3];
        p.scatter   = sound.knobs[0][4];
        p.input     = sound.knobs[0][5]; // Standardized Knob 6 = Input / Level

        p.length    = sound.knobs[1][0];
        p.reverb    = sound.knobs[1][1];
        p.filter    = sound.knobs[1][2];
        p.drift     = sound.knobs[1][3];
        p.failure   = sound.knobs[1][4];
        p.direction = sound.knobs[1][5];

        p.stability = sound.knobs[2][0];
        p.shape     = sound.knobs[2][1];
        p.shift     = sound.knobs[2][2];
        p.width     = sound.knobs[2][3];
        p.decay     = sound.knobs[2][4];
        p.octave    = sound.knobs[2][5];

        p.mode       = sound.switches[0];
        p.timing     = sound.switches[1];
        p.filterType = sound.switches[2];
        p.reverbType = sound.switches[3];

        p.engaged    = engaged;
        p.altFreeze  = altActive();
        p.tapIntervalSeconds = tapIntervalSeconds;
        p.hasTapTempo = hasTap;
    }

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

} // namespace airdebris
