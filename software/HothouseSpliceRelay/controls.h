#pragma once

#include "../SpliceRelayPedal/controls.h"
#include "presets.h"

namespace splicerelayv3 {
struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(*presets);
    static constexpr int programCount = 16;
    static constexpr int browsePage = 2;
    static constexpr int algorithmPosition = 1;
    static constexpr int infinityPosition = 2;

    Preset sound = presets[0];
    splicerelay::Parameters p;
    splicerelay::Stomp feet[2];
    int page = -1, preset = 0, infinity = 2;
    int guide = -1, direction = 0;
    float guideTime = 0, stepFlash = 0, saveFlash = 0;
    bool wrapped = false;
    int pendingPresetStep = 0;
    bool browserPresets = false;
    bool infinityActive = false;

    Controls() { feet[0].on = true; }

    bool shapePage() const { return page == 1; }

    float& knob(int index) {
        return shapePage() && (index == 3 || index == 4) ? sound.shape[index] : sound.main[index];
    }

    const splicerelaypedal::Preset* variant() const {
        return sound.variant < 0 ? nullptr : &splicerelaypedal::kPresets[sound.variant];
    }

    void apply(const Preset& next, int index) {
        if (next.program < 0 || next.program >= programCount ||
            next.variant < -1 || next.variant >= splicerelaypedal::kPresetCount ||
            next.infinity < 0 || next.infinity > 2) return;
        if (next.variant >= 0 && splicerelaypedal::kPresets[next.variant].program != next.program + 1) return;
        if (next.program != sound.program && infinity == 0) feet[1].on = false;
        sound = next;
        infinity = sound.infinity;
        preset = index;
        anchor = true;
    }

    void recall(int index) {
        if (index >= 0 && index < presetCount) apply(presets[index], index);
    }

    void selectProgram(int program) {
        if (program < 0 || program >= programCount) return;
        if (!algorithmBrowse && sound.program != program && infinity == 0) feet[1].on = false;
        sound.program = program;
        sound.variant = -1;
        // Centered P1/P2 give a repeatable start for a raw program.
        // Buffer and pitch pickup prevent the parked knobs from moving them.
        sound.main[3] = .5f;
        sound.main[4] = .5f;
        preset = -1;
        picked[3] = picked[4] = false;
        origin[3] = previous[3];
        origin[4] = previous[4];
        guide = -1;
    }

    void flash(bool didWrap) {
        wrapped = didWrap;
        stepFlash = .33f;
    }

    void releaseGestures() {
        for (auto& foot : feet) foot.release();
        pressed[0] = pressed[1] = false;
        canceled = false;
        feet[1].on = false;
    }

    void update(const fb::ControlInput& input, float seconds) {
        guideTime = std::max(0.f, guideTime - seconds);
        stepFlash = std::max(0.f, stepFlash - seconds);
        saveFlash = std::max(0.f, saveFlash - seconds);

        const bool nextAlgorithmBrowse = input.toggles[0] == browsePage &&
                                         input.toggles[1] == algorithmPosition;
        const bool browseModeChanged = algorithmBrowse != nextAlgorithmBrowse;
        if (browseModeChanged) {
            if (nextAlgorithmBrowse) {
                heldLoop = p.loop;
                heldInfinityActive = infinityActive;
            } else {
                picked[0] = false;
                origin[0] = previous[0] = input.knobs[0];
            }
            algorithmBrowse = nextAlgorithmBrowse;
            if (pressed[0] || pressed[1]) canceled = true;
        }

        if (page != input.toggles[0]) {
            const bool wasShape = shapePage();
            const bool initializing = page < 0;
            page = input.toggles[0];
            if (initializing) {
                physicalInfinity = infinity = input.toggles[2];
            } else if (wasShape != shapePage()) {
                for (int i = 3; i <= 4; ++i) {
                    picked[i] = false;
                    origin[i] = previous[i] = input.knobs[i];
                }
                guide = -1;
            }
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                canceled = true;
                for (auto& foot : feet) {
                    if (foot.previous) foot.on = foot.before;
                    foot.release();
                }
            }
        }
        if (!algorithmBrowse && physicalInfinity != input.toggles[2]) {
            physicalInfinity = infinity = input.toggles[2];
        }
        sound.infinity = infinity;

        if (anchor) {
            for (int i = 0; i < 6; ++i) {
                previous[i] = origin[i] = input.knobs[i];
                picked[i] = false;
            }
            guide = -1;
            anchor = false;
        }
        if (page == browsePage && input.down[0] && input.down[1]) canceled = true;
        for (int i = 0; i < 2; ++i) {
            if (!canceled && page == browsePage && pressed[i] && !input.down[i]) {
                step(i == 0 ? -1 : 1, algorithmBrowse);
            }
            if (!canceled && page != browsePage) feet[i].update(input.down[i], seconds);
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) canceled = false;

        for (int i = 0; i < 6; ++i) {
            if (i == 0 && algorithmBrowse) continue;
            const float current = input.knobs[i];
            float& target = knob(i);
            const bool moved = std::fabs(current - origin[i]) >= .012f;
            if (!picked[i] && moved) {
                if (std::fabs(current - target) <= .017f ||
                    (current - target) * (previous[i] - target) <= 0) {
                    picked[i] = true;
                    if (guide == i) guide = -1;
                } else {
                    guide = i;
                    direction = current < target ? 1 : -1;
                    guideTime = .6f;
                    origin[i] = current;
                }
            }
            if (picked[i] && std::fabs(current - target) >= .002f) target = current;
            previous[i] = current;
        }
        const auto* adjusted = variant();
        p.program = sound.program;
        p.p1 = adjusted ? adjusted->p1.map(sound.main[3]) : sound.main[3];
        p.p2 = adjusted ? adjusted->p2.map(sound.main[4]) : sound.main[4];
        const bool overrideRequested = page == browsePage ? input.toggles[1] == infinityPosition
                                                          : feet[1].on;
        infinityActive = algorithmBrowse ? heldInfinityActive : overrideRequested && infinity != 1;
        p.loop = algorithmBrowse ? heldLoop
              : infinityActive ? (infinity == 0 ? 1.f : .85f) : sound.main[0];
        p.feedback = sound.main[1];
        p.mix = sound.main[2];
        p.tone = sound.shape[3];
        p.trim = sound.shape[4];
        p.level = sound.main[5];
        p.on = feet[0].on;
    }

    int pickupDirection(int i) const {
        return guideTime > 0 && guide == i ? direction : 0;
    }

    bool light(int i) const {
        if (saveFlash > 0) return saveFlash > .22f || saveFlash <= .11f;
        if (stepFlash > 0 && i == 1) return stepFlash > .22f || (wrapped && stepFlash <= .11f);
        if (guide >= 0 && guideTime > 0) {
            return (direction < 0 ? 0 : 1) == i && (int(guideTime * 12) % 2 == 0);
        }
        if (page == browsePage) return i == 0;
        return i == 0 ? feet[0].on : feet[1].on && infinity != 1;
    }

private:
    bool anchor = true, canceled = false, pressed[2]{};
    bool algorithmBrowse = false, heldInfinityActive = false;
    float heldLoop = .4f;
    bool picked[6]{};
    float previous[6]{}, origin[6]{};
    int physicalInfinity = 2;

    void step(int delta, bool algorithms) {
        if (algorithms) {
            const int next = (sound.program + delta + programCount) % programCount;
            flash(sound.program + delta < 0 || sound.program + delta >= programCount);
            selectProgram(next);
        } else if (browserPresets) {
            pendingPresetStep = delta;
        } else {
            const int next = preset < 0 ? (delta > 0 ? 0 : presetCount - 1)
                                        : (preset + delta + presetCount) % presetCount;
            flash(preset >= 0 && (preset + delta < 0 || preset + delta >= presetCount));
            recall(next);
        }
    }
};
}
