#pragma once
#include <algorithm>
#include <cmath>
#include "../shared/control-input.h"
#include "patch.h"

namespace glassjaw {

// Six knobs are the live controls. The editor owns every other setting.
struct Controls {
    Patch* patch = nullptr;
    int page = -1, preset = 0;
    bool engaged = true, holdLatch = false, holdMomentary = false;
    bool hold = false;
    bool picked[6]{};
    float knobs[3][6]{};
    int switches[6]{};
    int deepIndex = 0;

    void setDeepMidi(int id, int midi) {
        if (!patch || id < 0 || id >= ParamCount) return;
        if (midi < 0) midi = 0;
        if (midi > 127) midi = 127;
        const Bound b = bound(id);
        patch->set(id, b.min + (float(midi) / 127.f) * (b.max - b.min));
        noteEditor(id);
        preset = 127;
        publishLive();
    }
    float pickupFlash = 0.f, presetFlash = 0.f;
    bool wrapped = false;
    void (*browse)(int direction) = nullptr;

    void recall(int index) {
        if (!patch) return;
        if (index < 0 || index >= presetCount()) index = 0;
        loadPreset(*patch, index);
        preset = index;
        for (bool& p : picked) p = false;
        anchor = true;
        publishLive();
    }

    void noteEditor(int id) {
        if (page < 0) return;
        for (int i = 0; i < 6; ++i) if (knobParam(page, i) == id) picked[i] = false;
    }

    bool holdActive() const { return page != 2 && (holdLatch || holdMomentary); }
    bool leftLight() const { return page == 2 || (pickupFlash > 0.f ? !engaged : engaged); }
    bool rightLight() const { return presetFlash > 0.f || holdActive(); }

    void releaseGestures() {
        pressed[0] = pressed[1] = false;
        holdTime[0] = holdTime[1] = 0.f;
        holdMomentary = false;
        cancel = false;
    }

    void update(const fb::ControlInput& input, float dt) {
        if (!patch) return;
        pullLive();
        pickupFlash = std::max(0.f, pickupFlash - dt);
        presetFlash = std::max(0.f, presetFlash - dt);
        const int next = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
        if (page != next) {
            page = next;
            anchor = true;
            if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) { cancel = true; holdMomentary = false; }
        }
        if (anchor) {
            for (int i = 0; i < 6; ++i) { previous[i] = origin[i] = input.knobs[i]; picked[i] = false; }
            previousMid = input.toggles[1];
            previousRight = input.toggles[2];
            anchor = false;
        }
        if (input.down[0] && input.down[1]) { cancel = true; holdMomentary = false; }
        for (int i = 0; i < 2; ++i) {
            if (input.down[i]) {
                if (!pressed[i]) holdTime[i] = 0.f;
                else holdTime[i] += dt;
            } else if (pressed[i]) {
                if (!cancel) {
                    if (page == 2) { if (i == 0 || i == 1) step(i == 0 ? -1 : 1); }
                    else if (i == 0) engaged = !engaged;
                    else if (holdTime[1] < .35f) { holdLatch = !holdLatch; holdMomentary = false; }
                    else holdMomentary = false;
                }
                holdTime[i] = 0.f;
            }
            if (input.down[i] && i == 1 && page != 2 && holdTime[1] >= .35f && !holdLatch) holdMomentary = true;
            pressed[i] = input.down[i];
        }
        if (!pressed[0] && !pressed[1]) cancel = false;

        for (int i = 0; i < 6; ++i) {
            const float value = fb::clamp(input.knobs[i]);
            const float target = targetKnob(page, i);
            const bool moved = std::fabs(value - origin[i]) >= .015f;
            const bool caught = std::fabs(value - target) <= .02f || (value - target) * (previous[i] - target) <= 0.f;
            if (!picked[i] && moved && caught) { picked[i] = true; pickupFlash = .1f; }
            if (picked[i]) applyKnob(page, i, value);
            previous[i] = value;
        }
        if (previousMid != input.toggles[1] && input.toggles[1] >= 0 && input.toggles[1] <= 2)
            patch->set(Track, float(input.toggles[1]));
        previousMid = input.toggles[1];
        if (previousRight != input.toggles[2] && input.toggles[2] >= 0 && input.toggles[2] <= 2)
            applyRight(page, input.toggles[2]);
        previousRight = input.toggles[2];
        hold = holdActive();
        publishLive();
    }

    float knobValue(int bank, int i) const { return targetKnob(bank, i); }

private:
    float previous[6]{}, origin[6]{}, holdTime[2]{};
    float sentKnobs[3][6]{};
    int sentSwitches[6]{};
    bool pressed[2]{}, anchor = true, cancel = false, liveReady = false;
    int previousMid = -1, previousRight = -1;

    void pullLive() {
        if (!liveReady) return;
        for (int b = 0; b < 3; ++b)
            for (int i = 0; i < 6; ++i)
                if (std::fabs(knobs[b][i] - sentKnobs[b][i]) > 0.006f)
                    applyKnob(b, i, knobs[b][i]);
        const bool mid = switches[0] != sentSwitches[0] || switches[2] != sentSwitches[2] || switches[4] != sentSwitches[4];
        if (mid) {
            int v = switches[0] != sentSwitches[0] ? switches[0] : switches[2] != sentSwitches[2] ? switches[2] : switches[4];
            if (v < 0) v = 0;
            if (v > 2) v = 2;
            patch->set(Track, float(v));
        }
        if (switches[1] != sentSwitches[1]) applyRight(0, switches[1] < 0 ? 0 : switches[1] > 2 ? 2 : switches[1]);
        if (switches[3] != sentSwitches[3]) applyRight(1, switches[3] < 0 ? 0 : switches[3] > 2 ? 2 : switches[3]);
        if (switches[5] != sentSwitches[5]) applyRight(2, switches[5] < 0 ? 0 : switches[5] > 2 ? 2 : switches[5]);
    }

    void publishLive() {
        if (!patch) return;
        for (int b = 0; b < 3; ++b)
            for (int i = 0; i < 6; ++i) {
                knobs[b][i] = targetKnob(b, i);
                sentKnobs[b][i] = knobs[b][i];
            }
        int track = int(patch->get(Track) + 0.5f);
        if (track < 0 || track > 2) track = 1;
        switches[0] = switches[2] = switches[4] = track;
        switches[1] = family();
        const int ft = int(patch->get(FiltType) + 0.5f);
        switches[3] = ft >= 8 ? 2 : ft >= 6 ? 1 : 0;
        int route = int(patch->get(Route) + 0.5f);
        if (route < 0) route = 0;
        if (route > 2) route = 2;
        switches[5] = route;
        for (int i = 0; i < 6; ++i) sentSwitches[i] = switches[i];
        liveReady = true;
    }

    int family() const {
        const int wave = int(patch->get(OscAWave));
        if (wave >= 50) return 2;
        if (wave >= 20) return 1;
        return 0;
    }

    int knobParam(int bank, int i) const {
        static const int map[3][6] = {
            {OscAWave, OscAPitch, Wet, FiltFreq, FiltRes, Glide},
            {OscBVol, OscBTune, FiltAdsr, Lfo1Rate, -1, Drive},
            {Dry, Sens, Hnx, DelMix, RevMix, AmpA}
        };
        if (bank < 0 || bank > 2) return -1;
        if (bank == 1 && i == 4) return modIndex(6, 1);
        return map[bank][i];
    }

    float targetKnob(int bank, int i) const {
        if (!patch) return .5f;
        if (bank == 0 && i == 0) {
            const int wave = int(patch->get(OscAWave));
            const int fam = family();
            const int lo = fam == 0 ? 0 : fam == 1 ? 20 : 50;
            const int hi = fam == 0 ? 19 : fam == 1 ? 49 : 79;
            if (wave < lo || wave > hi) return .5f;
            return float(wave - lo) / float(hi - lo);
        }
        if (bank == 0 && i == 1) return (patch->get(OscAPitch) + 24.f) / 48.f;
        if (bank == 1 && i == 1) return (patch->get(OscBTune) + 50.f) / 100.f;
        if (bank == 1 && i == 4) return patch->get(modIndex(6, 1));
        const int id = knobParam(bank, i);
        return id < 0 ? .5f : patch->get(id);
    }

    void applyKnob(int bank, int i, float value) {
        if (bank == 0 && i == 0) {
            const int fam = family();
            const int lo = fam == 0 ? 0 : fam == 1 ? 20 : 50;
            const int hi = fam == 0 ? 19 : fam == 1 ? 49 : 79;
            patch->set(OscAWave, float(lo) + value * float(hi - lo));
            return;
        }
        if (bank == 0 && i == 1) { patch->set(OscAPitch, value * 48.f - 24.f); return; }
        if (bank == 1 && i == 1) { patch->set(OscBTune, value * 100.f - 50.f); return; }
        if (bank == 1 && i == 4) { patch->set(modIndex(6, 1), value); return; }
        const int id = knobParam(bank, i);
        if (id >= 0) patch->set(id, value);
    }

    void applyRight(int bank, int value) {
        if (bank == 0) {
            const int lo = value == 0 ? 0 : value == 1 ? 20 : 50;
            const int wave = int(patch->get(OscAWave));
            const int cur = wave < 20 ? 0 : wave < 50 ? 1 : 2;
            if (cur != value) patch->set(OscAWave, float(lo));
        } else if (bank == 1) {
            patch->set(FiltType, value == 0 ? 2.f : value == 1 ? 7.f : 9.f);
        } else {
            patch->set(Route, float(value));
        }
    }

    void step(int direction) {
        const int count = presetCount();
        int next = preset + direction;
        const bool didWrap = next < 0 || next >= count;
        if (next < 0) next = count - 1;
        if (next >= count) next = 0;
        recall(next);
        wrapped = didWrap;
        presetFlash = .33f;
        if (browse) browse(direction);
    }
};

} // namespace glassjaw
