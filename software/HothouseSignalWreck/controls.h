#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "engine.h"
#include "presets.h"

namespace hhsignalwreck {

struct Controls {
    static constexpr int presetCount = sizeof(presets) / sizeof(presets[0]);
    static constexpr int presetPage = 2;

    Preset sound = presets[0];
    DeepPreset liveDeep = presets[0].deep;
    bool deepDirty = false; // true when edited via computer Deep Editor

    int page = -1, preset = 0;
    bool engaged = true;
    bool optionHold = false;
    bool page2Freeze = false;
    bool optionToggle = false;
    int  optionStep = 0;
    bool needleSkip = false;
    bool glitchRearm = false;
    bool hasTapTempo = false;
    float tapSeconds = 0.5f;

    bool picked[6]{};
    float pickupFlash = 0.0f, presetFlash = 0.0f, tapFlash = 0.0f, optFlash = 0.0f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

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
        liveDeep = next.deep;
        deepDirty = false;
        optionToggle = false;
        optionStep = 0;
        preset = -1;
        anchor = true;
    }

    void setDeepParam(int id, float value) {
        liveDeep.setDeep(id, value);
        deepDirty = true;
        preset = -1;
        // Keep key front-panel knobs visually synced when Mix or Engine changes from Deep Editor
        if (id == 69) sound.knobs[0][2] = fb::clamp(value);
        if (id == 0)  sound.knobs[1][0] = fb::clamp(value / 11.0f);
    }

    float getDeepParam(int id) const {
        return liveDeep.getDeep(id);
    }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.0f;
        optionHold = false;
        page2Freeze = false;
        needleSkip = false;
        glitchRearm = false;
        cancel = false;
    }

    // Apply physical knob/switch delta onto liveDeep so turning a knob overrides
    // just that control cleanly without wiping out the preset's deep Neuro parameters!
    void applyKnobEdit(int bank, int idx, float v) {
        v = fb::clamp(v);
        const int mode = liveDeep.engineMode;
        if (bank == 0) {
            // Page 0: Main (exact Artifakt front panel)
            switch (idx) {
                case 0: // DESTRUCT (per-engine mapping from Artifakt manual!)
                    if (mode == MODE_RADIO) {
                        liveDeep.failDropouts = v * 0.85f;
                        liveDeep.distDrive = 0.10f + v * 0.65f;
                        liveDeep.distMix = 0.20f + v * 0.55f;
                    } else if (mode == MODE_TAPE) {
                        liveDeep.compAmount = 0.15f + v * 0.50f;
                        liveDeep.distDrive = 0.05f + v * 0.70f;
                        liveDeep.distMix = 0.25f + v * 0.60f;
                        liveDeep.timeSaturation = 0.15f + v * 0.70f;
                    } else if (mode == MODE_UVERB) {
                        liveDeep.distDrive = v * 0.65f;
                        liveDeep.distMix = v * 0.75f;
                        liveDeep.timeSaturation = v * 0.65f;
                    } else if (mode == MODE_CRUSH) {
                        liveDeep.quantIntensity = int(v * 10.0f + 0.49f);
                        liveDeep.quantMix = (v > 0.02f) ? 1.0f : 0.0f;
                    } else if (mode == MODE_LADDER) {
                        liveDeep.distType = 2; // Asymmetric
                        liveDeep.distDrive = v * 0.85f;
                        liveDeep.distMix = (v > 0.02f) ? (0.35f + v * 0.60f) : 0.0f;
                    } else if (mode == MODE_VINYL) {
                        liveDeep.vinylCrackle = v;
                    } else if (mode == MODE_STORYBOOK) {
                        // Ottobit X Storybook Destruct = Pre-Filter Dusty Film/Noise [FILTER] + subtle tape warmth
                        liveDeep.vinylCrackle = v * 0.85f;
                        liveDeep.noiseLevel = v * 0.55f;
                        liveDeep.timeSaturation = 0.08f + v * 0.35f;
                    } else if (mode == MODE_METEORE) {
                        // Caroline Meteore Attack: Pre-Gain overdrive into Belton reverb tank (dry stays clean!)
                        liveDeep.distDrive = v;
                        liveDeep.timeSaturation = 0.20f + v * 0.65f;
                    } else if (mode == MODE_RANDOMATIC) {
                        // Super Neo-Matic Vintage 8-bit grit / Tape T burned-tape saturation
                        liveDeep.distDrive = v * 0.72f;
                        liveDeep.distMix = v * 0.78f;
                        liveDeep.quantIntensity = int(v * 6.0f + 0.49f);
                        liveDeep.quantMix = v * 0.55f;
                    } else if (mode == MODE_FALMA) {
                        // Pladask Falma System Clock (CLK) degradation
                        liveDeep.sampleRateHz = detail::mapLog(1.0f - v * 0.85f, 2400.0f, 48000.0f);
                        liveDeep.sampleRateMix = (v > 0.04f) ? (0.35f + v * 0.65f) : 0.0f;
                        liveDeep.distDrive = v * 0.42f;
                        liveDeep.distMix = v * 0.48f;
                    } else if (mode == MODE_BITRMAN) {
                        // Alesis Bitrman Bitrness depth (FM/Comb/Ring + Drive)
                        liveDeep.ringMix = 0.25f + v * 0.72f;
                        liveDeep.distDrive = 0.15f + v * 0.75f;
                        liveDeep.distMix = 0.30f + v * 0.62f;
                    } else { // GLITCH
                        liveDeep.distType = 5; // Smooth Diode
                        liveDeep.distDrive = v * 0.72f;
                        liveDeep.distMix = (v > 0.02f) ? (0.30f + v * 0.60f) : 0.0f;
                    }
                    break;
                case 1: // FILTER (Ladder LPF or Treble shelf)
                    if (mode == MODE_CRUSH || mode == MODE_LADDER || mode == MODE_GLITCH ||
                        mode == MODE_STORYBOOK || mode == MODE_FALMA || mode == MODE_BITRMAN) {
                        liveDeep.ladderFreq = detail::mapLog(v, 70.0f, 16000.0f);
                    } else {
                        liveDeep.eqTrebleDb = (v - 0.5f) * 20.0f; // Noon = flat treble
                        liveDeep.ladderFreq = detail::mapLog(0.35f + v * 0.65f, 900.0f, 16500.0f);
                    }
                    break;
                case 2: // MIX (Hothouse standard Knob 3 = Mix)
                    liveDeep.masterMix = v;
                    break;
                case 3: // VARY (per-engine macro!)
                    if (mode == MODE_RADIO) {
                        liveDeep.compAmount = v;
                    } else if (mode == MODE_TAPE) {
                        liveDeep.timeMs = 0.8f + v * v * 287.0f; // 0.8 ms flange -> 288 ms delay
                    } else if (mode == MODE_UVERB) {
                        liveDeep.timeFeedback = 0.25f + v * 0.70f;
                    } else if (mode == MODE_CRUSH) {
                        liveDeep.sampleRateHz = detail::mapLog(v, 650.0f, 48000.0f);
                        liveDeep.sampleRateMix = (v < 0.98f) ? 1.0f : 0.0f;
                    } else if (mode == MODE_LADDER) {
                        liveDeep.envDest[ENV_LADDER_FREQ] = (v - 0.5f) * 2.0f;
                    } else if (mode == MODE_VINYL) {
                        liveDeep.vinylRumble = v * 0.75f;
                        liveDeep.distDrive = v * 0.55f;
                        liveDeep.distMix = v * 0.65f;
                    } else if (mode == MODE_STORYBOOK) {
                        // Storybook VHS Reverb bloom & decay
                        liveDeep.timeFeedback = 0.42f + v * 0.50f;
                        liveDeep.timeMix = 0.35f + v * 0.58f;
                    } else if (mode == MODE_METEORE) {
                        // Caroline Meteore Size & Regeneration (pre-delay gap + tank decay)
                        liveDeep.timeMs = 55.0f + v * 95.0f;
                        liveDeep.timeFeedback = 0.45f + v * 0.48f;
                    } else if (mode == MODE_RANDOMATIC) {
                        // Randomatic delay time / Slow Loris envelope pitch-droop sensitivity
                        liveDeep.timeMs = 12.0f + v * 165.0f;
                        if (liveDeep.envDest[ENV_DELAY_TIME] > 0.05f) liveDeep.envDest[ENV_DELAY_TIME] = 0.20f + v * 0.78f;
                    } else if (mode == MODE_FALMA) {
                        // Pladask Falma AM Depth & Rate (subtle flutter -> choppy sub-audio dropouts)
                        liveDeep.tremoloDepth = v * 0.90f;
                        liveDeep.mainLfoRate = detail::mapLog(v, 0.6f, 16.0f);
                    } else if (mode == MODE_BITRMAN) {
                        // Alesis Bitrman FM / Comb / Ring Carrier Frequency
                        liveDeep.ringFreq = detail::mapLog(v, 65.0f, 2200.0f);
                    } else { // GLITCH
                        liveDeep.glitchThreshUp = 0.42f - v * 0.37f;
                        liveDeep.glitchThreshDn = liveDeep.glitchThreshUp * 0.45f;
                    }
                    break;
                case 4: // MOD DEPTH
                    if (mode == MODE_TAPE) {
                        liveDeep.timeLfoDepth = v;
                        liveDeep.timeCrinkle = v * 0.65f;
                    } else if (mode == MODE_LADDER) {
                        liveDeep.ladderLfoDepth = v;
                    } else if (mode == MODE_RADIO) {
                        liveDeep.timeLfoDepth = v * 0.55f;
                        liveDeep.tremoloDepth = v * 0.50f;
                    } else if (mode == MODE_GLITCH) {
                        liveDeep.glitchPitchMin = -12.0f * v;
                        liveDeep.glitchPitchMax =  12.0f * v;
                    } else if (mode == MODE_METEORE) {
                        // Meteore Mod Depth = Rhythmic Vary Pre-Delay Warble depth (0 = steady, >0 = periodic nudges!)
                        liveDeep.tremoloDepth = v;
                        liveDeep.timeLfoDepth = 0.18f + v * 0.28f;
                    } else if (mode == MODE_FALMA) {
                        liveDeep.timeLfoDepth = v;
                        liveDeep.timeLfoRate = detail::mapLog(v, 0.35f, 6.5f);
                    } else {
                        liveDeep.timeLfoDepth = v;
                    }
                    break;
                case 5: // LEVEL (Hothouse standard Knob 6 = Level; handled via RuntimeActions)
                    break;
            }
        } else if (bank == 1) {
            // Page 1: Shape & Engine
            switch (idx) {
                case 0: { // Engine Select (all 12 Core Engines: 0..6 = Artifakt 7, 7..11 = Storybook/Meteore/Randomatic/Falma/Bitrman)
                    const int newMode = std::min(11, int(v * 11.99f));
                    if (newMode != liveDeep.engineMode) {
                        const float curMix = liveDeep.masterMix;
                        const int tplIdx = (newMode < 7) ? newMode : (32 + (newMode - 7));
                        if (tplIdx < presetCount) {
                            liveDeep = presets[tplIdx].deep;
                            liveDeep.masterMix = curMix;
                            optionToggle = false;
                            optionStep = 0;
                        }
                    }
                    break;
                }
                case 1: // Time / Decay
                    liveDeep.timeMs = 1.0f + v * v * 480.0f;
                    break;
                case 2: // Feedback / Comp
                    liveDeep.timeFeedback = v * 0.94f;
                    break;
                case 3: // Old Gear Voicing (all 13 curves)
                    liveDeep.oldGearCurve = std::min(12, int(v * 12.99f));
                    break;
                case 4: // Vinyl & Dynamic Noise Level (physical crackle/pops/scratch + engine-dynamic bed)
                    liveDeep.vinylCrackle = v * 0.95f;
                    if (mode == MODE_VINYL) {
                        liveDeep.vinylRumble = 0.10f + v * 0.55f;
                        liveDeep.noiseLevel  = v * 0.14f;
                    } else {
                        liveDeep.vinylRumble = v * 0.22f;
                        liveDeep.noiseLevel  = v * 0.36f;
                    }
                    if (liveDeep.noiseType == 2) liveDeep.noiseType = 3; // warm Pink bed, never flat white hiss
                    break;
                case 5: // Env Sensitivity
                    liveDeep.envSensitivity = v;
                    break;
            }
        } else {
            // Page 2: Mod & Presets
            switch (idx) {
                case 0: liveDeep.mainLfoRate = detail::mapLog(v, 0.05f, 22.0f); break;
                case 1: liveDeep.ladderLfoDepth = (v - 0.5f) * 2.0f; break;
                case 2: liveDeep.mainLfoShape = std::min(10, int(v * 10.99f)); break;
                case 3: liveDeep.timeLfoRate = detail::mapLog(v, 0.08f, 9.0f); break;
                case 4: liveDeep.timeLfoDepth = v; break;
                case 5: liveDeep.timeLfoShape = std::min(5, int(v * 5.99f)); break;
            }
        }
    }

    void applySwitchEdit(int bank, int swIdx, int val) {
        const int mode = liveDeep.engineMode;
        if (bank == 0 && swIdx == 0) {
            // Page 0 Mid: BANDWIDTH (per-engine voicing/mode!)
            if (mode == MODE_RADIO || mode == MODE_CRUSH || mode == MODE_VINYL || mode == MODE_FALMA) {
                liveDeep.oldGearCurve = (val == 0) ? 12 : ((val == 1) ? 10 : 8); // Extreme -> Mid -> Full
            } else if (mode == MODE_TAPE) {
                liveDeep.timeType = (val == 0) ? 8 : ((val == 1) ? 2 : 0); // Thru-Zero / Chorus-Doubler / Ping-Pong
            } else if (mode == MODE_LADDER) {
                liveDeep.ladderQ = (val == 0) ? 0.22f : ((val == 1) ? 0.58f : 0.86f);
            } else if (mode == MODE_GLITCH) {
                liveDeep.glitchRateMode = (val == 0) ? 0 : ((val == 1) ? 2 : 3); // 3kHz -> 12kHz -> 24kHz
            } else if (mode == MODE_STORYBOOK) {
                liveDeep.ladderFreq = (val == 0) ? 820.0f : ((val == 1) ? 1250.0f : 2200.0f); // Dark -> Storybook -> Airy
            } else if (mode == MODE_RANDOMATIC) {
                // Super Neo-Matic Vintage 8-bit / Modern 24-bit / Tape T Burned Fuzz
                liveDeep.quantIntensity = (val == 0) ? 5 : ((val == 1) ? 0 : 4);
                liveDeep.quantMix = (val == 0) ? 0.72f : ((val == 1) ? 0.0f : 0.45f);
                liveDeep.failDropouts = (val == 2) ? 0.48f : 0.0f;
            } else if (mode == MODE_BITRMAN) {
                // Alesis Bitrman Configure: 0=Series, 1=Parallel Phaser, 2=Post-Comp Crush
                liveDeep.destParallel = (val == 1) ? 1 : 0;
                liveDeep.compLocation = (val == 2) ? 1 : 0;
            }
        } else if (bank == 0 && swIdx == 1) {
            // Page 0 Right: Bus Routing (0=Series, 1=Parallel, 2=Post-Comp)
            liveDeep.destParallel = (val == 1) ? 1 : 0;
            liveDeep.compLocation = (val == 2) ? 1 : 0;
            if (val == 1) liveDeep.destCleanLvl = 0.45f;
        } else if (bank == 1 && swIdx == 0) {
            // Page 1 Mid: Distortion Family (0=Tape/Diode, 1=Octave/Fold, 2=Gated/Bit)
            if (val == 0) { liveDeep.distType = 1; liveDeep.distGermanium = 1; }
            else if (val == 1) { liveDeep.distType = 9; liveDeep.distGermanium = 0; }
            else { liveDeep.distType = 15; liveDeep.quantMode = 0; }
        } else if (bank == 1 && swIdx == 1) {
            // Page 1 Right: Time Engine Family (0=Tape/Warp, 1=uVerb, 2=Delay/Flange)
            if (val == 0) { liveDeep.timeType = 4; liveDeep.timeMix = std::max(liveDeep.timeMix, 0.65f); }
            else if (val == 1) { liveDeep.timeType = 6; liveDeep.timeMix = std::max(liveDeep.timeMix, 0.50f); }
            else { liveDeep.timeType = 0; liveDeep.timeMix = std::max(liveDeep.timeMix, 0.45f); }
        } else if (bank == 2 && swIdx == 0) {
            // Page 2 Mid: Clock Subdiv (0=Quarter, 1=Dotted8th, 2=Eighth) -> read via actions()
        } else if (bank == 2 && swIdx == 1) {
            // Page 2 Right: Glitch Pattern Group (0=Oct-5th, 1=Triad/Scale, 2=Chromatic/Pent)
            liveDeep.glitchPattern = (val == 0) ? 1 : ((val == 1) ? 4 : 7);
        }
    }

    RuntimeActions actions() const {
        RuntimeActions a;
        a.engaged          = engaged;
        a.optionHold       = optionHold;
        a.page2Freeze      = page2Freeze;
        a.optionToggle     = optionToggle;
        a.optionStep       = optionStep;
        a.needleSkip       = needleSkip;
        a.glitchRearmPulse = glitchRearm;
        a.hasTapTempo      = hasTapTempo;
        a.tapSeconds       = tapSeconds;
        a.clockSubdiv      = sound.switches[4];
        a.outputLevel      = fb::clamp(sound.knobs[0][5]);
        a.bandwidth        = sound.switches[0];
        return a;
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
        optFlash    = std::max(0.0f, optFlash - dt);
        needleSkip  = false;
        glitchRearm = false;

        const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != nextPage) {
            page = nextPage;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) {
                cancel = true;
                optionHold = false;
                page2Freeze = false;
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
            optionHold = false;
            page2Freeze = false;
        }

        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) {
                    holdTime[i] = 0.0f;
                    if (!cancel) {
                        if (page == 1 && i == 0) {
                            registerTap();
                        } else if (page == 1 && i == 1) {
                            page2Freeze = true;
                        }
                    }
                } else {
                    holdTime[i] += dt;
                    if (!cancel && page == 0 && i == 1 && holdTime[1] >= 0.22f) {
                        optionHold = true;
                    }
                }
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == presetPage) {
                        step(i == 0 ? -1 : 1);
                    } else if (page == 0 && i == 0) {
                        engaged = !engaged;
                    } else if (page == 0 && i == 1 && !optionHold) {
                        // Short tap on Page 0 Right Footswitch = Artifakt OPTION tap!
                        optFlash = 0.16f;
                        const int m = liveDeep.engineMode;
                        if (m == MODE_TAPE) {
                            registerTap();
                        } else if (m == MODE_VINYL) {
                            needleSkip = true;
                        } else if (m == MODE_GLITCH) {
                            glitchRearm = true;
                        } else if (m == MODE_BITRMAN) {
                            optionStep = (optionStep % 4) + 1; // Cycle FM -> Comb -> Decimator -> Ring!
                        } else {
                            // Radio/Storybook noise toggle, uVerb grit, Crush chorus, Ladder delay, Meteore bright, Randomatic LFO park, Falma phono horn
                            optionToggle = !optionToggle;
                        }
                    }
                }
                holdTime[i] = 0.0f;
                if (i == 1) {
                    optionHold = false;
                    page2Freeze = false;
                }
            }
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;

        // Soft-takeover (catch-up) on all 6 knobs for active page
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
                applyKnobEdit(bank, i, value);
                preset = -1;
            }
            previous[i] = value;
        }

        // Middle toggle (toggle-1): per-page switches[bank * 2]
        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2) {
            sound.switches[bank * 2] = input.toggles[1];
            applySwitchEdit(bank, 0, input.toggles[1]);
            preset = -1;
        }
        previousMid = input.toggles[1];

        // Right toggle (toggle-2): per-page switches[bank * 2 + 1]
        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2) {
            sound.switches[bank * 2 + 1] = input.toggles[2];
            applySwitchEdit(bank, 1, input.toggles[2]);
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
        if (optionHold || page2Freeze || optionToggle || optFlash > 0.0f) return 1.0f;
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
        if (delta >= 0.12f && delta <= 2.2f) {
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

} // namespace hhsignalwreck
