#pragma once
#include <algorithm>
#include "../shared/control-input.h"
#include "slot-base.h"

namespace hhbundle {

// Live hands-free Effect Picker for the Hothouse bundle.
// - Normal play: hold BOTH footswitches together for 2.0 s on Main or Shape
//   (never on Down · Presets, so browser preset-save stays clear) -> enters Picker.
// - In Picker mode:
//     * Both LEDs blink alternately at 4 Hz; audio passes clean dry. Entering is silent.
//     * Tap Left footswitch: previous effect (wraps at the ends) & speaks its name.
//     * Tap Right footswitch: next effect (wraps at the ends) & speaks its name.
//     * Hold BOTH footswitches for 0.6 s: confirms & loads candidate effect,
//       saves choice, flashes both LEDs solid, and returns to Play mode.
struct Picker {
    static constexpr float kEnterHoldSec   = 2.0f;
    static constexpr float kConfirmHoldSec = 0.6f;
    static constexpr float kConfirmFlash   = 0.45f;

    enum class Mode { Playing, Picking };

    struct Event {
        bool enteredPicker = false;
        bool speakCandidate = false;
        bool confirmLoad = false;
        int slotIndex = 0;
    };

    Mode mode = Mode::Playing;
    int activeSlot = 0;
    int candidate = 0;

    float bothHoldSec = 0.0f;
    float blinkClock = 0.0f;
    float confirmFlashSec = 0.0f;
    bool waitReleaseAll = false;
    bool prevDown[2]{};
    bool singleCandidate[2]{};

    void init(int initialSlot) {
        activeSlot = slotAvailable(initialSlot) ? initialSlot : 0;
        candidate = activeSlot;
        mode = Mode::Playing;
        bothHoldSec = 0.0f;
        blinkClock = 0.0f;
        confirmFlashSec = 0.0f;
        waitReleaseAll = false;
        prevDown[0] = prevDown[1] = false;
        singleCandidate[0] = singleCandidate[1] = false;
    }

    bool isPicking() const { return mode == Mode::Picking; }

    // While waiting for release right after confirming, suppress footswitches
    // so the newly loaded effect does not see a stray tap.
    bool suppressSlotFootswitches() const { return mode == Mode::Picking || waitReleaseAll; }

    Event update(const fb::ControlInput& input, float dt) {
        Event ev{};
        ev.slotIndex = candidate;
        blinkClock += dt;
        confirmFlashSec = std::max(0.0f, confirmFlashSec - dt);

        const bool lDown = input.down[0];
        const bool rDown = input.down[1];
        const bool bothDown = lDown && rDown;
        const bool neitherDown = !lDown && !rDown;
        const int page = input.toggles[0]; // 0 = Main, 1 = Shape, 2 = Presets

        if (waitReleaseAll) {
            if (neitherDown) {
                waitReleaseAll = false;
                bothHoldSec = 0.0f;
                singleCandidate[0] = singleCandidate[1] = false;
            }
            prevDown[0] = lDown;
            prevDown[1] = rDown;
            return ev;
        }

        if (mode == Mode::Playing) {
            // Only enter Picker on Main (0) or Shape (1), never on Presets (2)
            if (bothDown && page != 2) {
                bothHoldSec += dt;
                if (bothHoldSec >= kEnterHoldSec) {
                    mode = Mode::Picking;
                    candidate = activeSlot;
                    bothHoldSec = 0.0f;
                    blinkClock = 0.0f;
                    waitReleaseAll = true;
                    ev.enteredPicker = true; // silent: names are spoken only on steps
                    ev.slotIndex = candidate;
                }
            } else {
                bothHoldSec = 0.0f;
            }
        } else {
            // Mode::Picking
            if (bothDown) {
                singleCandidate[0] = singleCandidate[1] = false;
                bothHoldSec += dt;
                if (bothHoldSec >= kConfirmHoldSec) {
                    mode = Mode::Playing;
                    activeSlot = candidate;
                    bothHoldSec = 0.0f;
                    confirmFlashSec = kConfirmFlash;
                    waitReleaseAll = true;
                    ev.confirmLoad = true;
                    ev.slotIndex = activeSlot;
                }
            } else {
                bothHoldSec = 0.0f;
                // Detect clean single-switch press-and-release taps
                for (int i = 0; i < 2; ++i) {
                    const bool downNow = input.down[i];
                    const bool otherDown = input.down[1 - i];
                    if (downNow && !prevDown[i] && !otherDown) {
                        singleCandidate[i] = true;
                    } else if (!downNow && prevDown[i] && singleCandidate[i]) {
                        singleCandidate[i] = false;
                        const int dir = (i == 0) ? -1 : 1;
                        do {
                            candidate = (candidate + dir + kSlotCount) % kSlotCount;
                        } while (!slotAvailable(candidate));
                        ev.speakCandidate = true;
                        ev.slotIndex = candidate;
                    }
                    if (otherDown) singleCandidate[i] = false;
                }
            }
        }

        prevDown[0] = lDown;
        prevDown[1] = rDown;
        return ev;
    }

    // Returns true if Picker wants to override the LEDs (blinking in Picker or
    // solid confirmation flash right after loading).
    bool overrideLights(float& leftOut, float& rightOut) const {
        if (mode == Mode::Picking) {
            // Alternating 4 Hz blink so Picker mode is unmistakable
            const bool phase = (int(blinkClock * 8.0f) & 1) == 0;
            leftOut = phase ? 1.0f : 0.0f;
            rightOut = phase ? 0.0f : 1.0f;
            return true;
        }
        if (confirmFlashSec > 0.0f) {
            leftOut = 1.0f;
            rightOut = 1.0f;
            return true;
        }
        return false;
    }
};

} // namespace hhbundle
