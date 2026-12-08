#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "beads/dsp/processor.h"
#include "presets.h"

namespace hhdriftloom {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    int page = -1, preset = 0;
    bool engaged = true, freeze = false, seedHeld = false;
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
        outputGain = 0.5f + sound.knobs[0][5];
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0;
        seedHeld = false;
        cancel = false;
    }

    beads::Processor::Media media() const {
        const int q = sound.switches[0];
        if (q == 0) return beads::Processor::MEDIA_DIGITAL;
        if (q == 1) return beads::Processor::MEDIA_VINTAGE_DIGITAL;
        return sound.switches[2] == 0
            ? beads::Processor::MEDIA_CLEAN_TAPE
            : beads::Processor::MEDIA_DIRTY_TAPE;
    }

    bool monoBuffer() const {
        return sound.switches[3] == 1;
    }

    beads::SeedButtonState seedState() const {
        if (sound.switches[1] == 1) {
            return seedHeld ? beads::SEED_BUTTON_STATE_ON : beads::SEED_BUTTON_STATE_OFF;
        }
        return beads::SEED_BUTTON_STATE_LOCKED;
    }

    void fillProcessor(beads::ModulatedParameter& density,
                       beads::Parameters& params,
                       beads::Processor::MixParameters& mix) const {
        const auto& m = sound.knobs[0];
        const auto& s = sound.knobs[1];

        density.base = fb::clamp(m[1]);
        density.cv = 0.f;

        auto atten = [](float k) {
            const float centered = (fb::clamp(k) - 0.5f) * 2.f;
            return std::fabs(centered) < 0.04f ? 0.f : centered;
        };

        params.time = {fb::clamp(m[0]), atten(s[2]), 0.f, false};
        params.size = {fb::clamp(m[3]), atten(s[3]), 0.f, false};
        params.shape = {fb::clamp(m[4]), 0.f, 0.f, false};
        const float pitchNorm = fb::clamp(s[5]);
        const float pitchSt = std::fabs(pitchNorm - 0.5f) < 0.02f ? 0.f : (pitchNorm - 0.5f) * 48.f;
        params.pitch = {pitchSt, atten(s[4]), 0.f, false};
        params.monophonic_mode = (sound.switches[3] == 2);

        mix.feedback = fb::clamp(s[0]);
        mix.dry_wet = fb::clamp(m[2]); // Standardized Knob 3 = Mix
        mix.reverb_amount = fb::clamp(s[1]);
        mix.output_gate = false;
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
                seedHeld = false;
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
            seedHeld = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0;
                else holdTime[i] += dt;
                if (!cancel && page != presetPage && i == 1 && sound.switches[1] == 1 && holdTime[1] >= .25f) {
                    seedHeld = true;
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (i == 0) {
                        engaged = !engaged;
                    } else if (!seedHeld) {
                        freeze = !freeze;
                    }
                }
                holdTime[i] = 0;
                if (i == 1) seedHeld = false;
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

        outputGain = 0.5f + sound.knobs[0][5];
    }

    bool leftLight() const {
        return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
    }

    bool rightLight() const {
        if (page == presetPage) {
            return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
        }
        return freeze || seedHeld;
    }

  private:
    bool anchor = true, cancel = false, pressed[2]{};
    float holdTime[2]{};
    float previous[6]{}, origin[6]{};
    int previousSwitch[2]{};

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

} // namespace hhdriftloom
