#pragma once
#include <algorithm>
#include <cmath>
#include "engine.h"
#include "presets.h"
#include "../shared/control-input.h"

namespace needleskip {

struct Controller {
  static constexpr int presetPage = 2;

  Parameters p;
  float knobs[2][6]{};
  int switches[4]{}; // 0: Mode, 1: Aux Action, 2: Grid, 3: Layer
  int page = -1, preset = 0;
  bool latchScatter = true;
  bool previousRecording = false;
  float tapTimer = 999.f;
  float lastTappedBpm = 120.f;
  float tapTempoOverride = -1.f;
  bool picked[6]{};
  float pickupFlash = 0.f, presetFlash = 0.f;
  bool wrapped = false;
  void (*browse)(int direction) = nullptr;

  Controller() { recall(0); }

  int soundPage() const { return page == 1 ? 1 : 0; }

  void flashNavigation(bool didWrap) {
    wrapped = didWrap;
    presetFlash = .33f;
  }

  void observeRecording(const Engine& engine) {
    if (previousRecording && !p.recActive && engine.isDiscrete && engine.loopLength > 100) {
      const double loopSeconds = double(engine.loopLength) / engine.sampleRate;
      const double barSeconds = p.mode == 1 ? loopSeconds * 0.5 : loopSeconds;
      const float bpm = std::clamp(float(240.0 / barSeconds), 60.f, 240.f);
      tapTempoOverride = (bpm - 60.f) / 180.f;
    }
    previousRecording = p.recActive;
  }

  void recall(int index) {
    if (index < 0 || index >= presetCount) return;
    apply(factory[index]);
    preset = index;
  }

  void apply(const Preset& next) {
    for (int i = 0; i < 6; ++i) {
      knobs[0][i] = next.main[i];
      knobs[1][i] = next.second[i];
    }
    switches[0] = next.engine;
    switches[1] = next.motion;
    switches[2] = next.steps;
    switches[3] = next.shape;
    preset = -1;
    latchScatter = true;
    p.scatterActive = true;
    p.isPlaying = true;
    p.recActive = false;
    tapTempoOverride = -1.f;
    anchor = true;
    sync();
  }

  void releaseGestures() {
    pressed[0] = pressed[1] = false;
    holdTime[0] = holdTime[1] = 0.f;
    holdHandled[0] = holdHandled[1] = false;
    cancel = false;
    sync();
  }

  void update(const fb::ControlInput& input, float dt) {
    pickupFlash = std::max(0.f, pickupFlash - dt);
    presetFlash = std::max(0.f, presetFlash - dt);
    tapTimer += dt;
    p.clearTrigger = false;
    p.syncTrig = false;

    const int nextPage = input.toggles[0] < 0 ? 0 : (input.toggles[0] > 2 ? 2 : input.toggles[0]);
    if (page != nextPage) {
      const int prevBank = soundPage();
      const bool firstPage = page < 0;
      page = nextPage;
      anchor = anchor || firstPage || prevBank != soundPage();
      if (pressed[0] || pressed[1] || input.down[0] || input.down[1]) cancel = true;
    }

    if (anchor) {
      for (int i = 0; i < 6; ++i) {
        previous[i] = origin[i] = input.knobs[i];
        picked[i] = false;
      }
      for (int i = 0; i < 2; ++i) previousSwitch[i] = input.toggles[i + 1];
      anchor = false;
    }

    if (input.down[0] && input.down[1]) cancel = true;

    const int auxAssign = switches[1];
    if (page == presetPage) {
      for (int i = 0; i < 2; ++i) {
        if (!input.down[i] && pressed[i] && !cancel) step(i == 0 ? -1 : 1);
        pressed[i] = input.down[i];
      }
      holdTime[0] = holdTime[1] = 0.f;
      holdHandled[0] = holdHandled[1] = false;
    } else {
      // Left footswitch: Rec / Play / Overdub (hold >0.6s clears back to rolling)
      if (input.down[0]) {
        holdTime[0] += dt;
        if (!cancel && holdTime[0] > 0.60f && !holdHandled[0]) {
          holdHandled[0] = true;
          p.recActive = false;
          p.isPlaying = true;
          p.clearTrigger = true;
        }
      } else {
        if (pressed[0] && !cancel && holdTime[0] <= 0.60f && !holdHandled[0]) {
          p.recActive = !p.recActive;
          p.isPlaying = true;
        }
        holdTime[0] = 0.f;
        holdHandled[0] = false;
      }
      pressed[0] = input.down[0];

      // Right footswitch: Latching / Momentary Scatter / Tap Tempo
      if (auxAssign == 0) {
        if (pressed[1] && !input.down[1] && !cancel && !holdHandled[1]) latchScatter = !latchScatter;
        p.scatterActive = latchScatter;
      } else if (auxAssign == 1) {
        p.scatterActive = !cancel && input.down[1];
      } else {
        if (!pressed[1] && input.down[1] && !cancel && !holdHandled[1]) {
          if (tapTimer >= 0.15f && tapTimer <= 2.5f) {
            lastTappedBpm = std::clamp(60.0f / tapTimer, 60.f, 240.f);
            tapTempoOverride = (lastTappedBpm - 60.f) / 180.f;
          }
          p.syncTrig = true;
          tapTimer = 0.f;
        }
        if (input.down[1]) {
          holdTime[1] += dt;
          if (!cancel && holdTime[1] > 0.60f && !holdHandled[1]) {
            holdHandled[1] = true;
            latchScatter = !latchScatter;
          }
        }
        p.scatterActive = latchScatter;
      }
      if (!input.down[1]) {
        holdTime[1] = 0.f;
        holdHandled[1] = false;
      }
      pressed[1] = input.down[1];
    }
    if (!pressed[0] && !pressed[1]) cancel = false;

    const int bank = soundPage();
    for (int i = 0; i < 6; ++i) {
      const float value = input.knobs[i];
      float& target = knobs[bank][i];
      const bool moved = std::fabs(value - origin[i]) >= .015f;
      const bool caught = std::fabs(value - target) <= .018f ||
          (value - target) * (previous[i] - target) <= 0;
      if (!picked[i] && moved && caught) {
        picked[i] = true;
        pickupFlash = .10f;
      }
      if (picked[i] && std::fabs(value - target) >= .002f) {
        target = value;
        if (i == 5) tapTempoOverride = -1.f;
      }
      previous[i] = value;
    }

    for (int i = 0; i < 2; ++i) {
      const int value = input.toggles[i + 1];
      if (previousSwitch[i] != value && value >= 0 && value <= 2) {
        switches[bank * 2 + i] = value;
      }
      previousSwitch[i] = value;
    }

    sync();
  }

  bool leftLight() const {
    const bool on = p.recActive || p.isPlaying;
    return page == presetPage || (pickupFlash > 0 ? !on : on);
  }

  bool rightLight() const {
    if (page == presetPage) {
      return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
    }
    return p.scatterActive;
  }

 private:
  bool anchor = true, cancel = false, pressed[2]{}, holdHandled[2]{};
  float holdTime[2]{};
  float previous[6]{}, origin[6]{};
  int previousSwitch[2]{};

  void sync() {
    const int layer = switches[3]; // 0: Main, 1: Intense (Shape), 2: Half-Depth
    const int src = (layer == 1) ? 1 : 0;
    p.depth   = knobs[src][0] * (layer == 2 ? 0.5f : 1.0f);
    p.type    = knobs[src][1];
    p.mix     = knobs[src][2];
    p.bloom   = knobs[src][3];
    p.filter  = knobs[src][4];
    p.tempo   = tapTempoOverride >= 0.f ? tapTempoOverride : knobs[src][5];
    p.mode    = switches[0];
    p.auxMode = switches[1];
    p.grid    = switches[2];
  }

  void step(int direction) {
    if (browse) {
      browse(direction);
      return;
    }
    const int next = preset < 0 ? (direction > 0 ? 0 : presetCount - 1)
                                : (preset + direction + presetCount) % presetCount;
    const bool didWrap = preset >= 0 && (preset + direction < 0 || preset + direction >= presetCount);
    recall(next);
    flashNavigation(didWrap);
  }
};

} // namespace needleskip
