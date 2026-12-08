#pragma once
#include <algorithm>
#include <cmath>
#include "engine.h"
#include "presets.h"
#include "../shared/control-input.h"

namespace strings_space {

struct Controller {
  static constexpr int presetPage = 2;

  Parameters p;
  float knobs[2][6]{};
  int switches[4]{}; // 0: Mode, 1: Wave, 2: Aux Action, 3: Morph Speed
  int page = -1, preset = 0;
  bool engaged = true, hold = false, morphTargetB = false;
  float morphAmount = 0.f;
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
    morphTargetB = false;
    morphAmount = 0.f;
    hold = false;
    anchor = true;
    sync();
  }

  void releaseGestures() {
    pressed[0] = pressed[1] = false;
    cancel = false;
    hold = false;
    sync();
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

    const int auxAction = switches[2]; // 0: Morph A<->B, 1: Hold latch, 2: Hold momentary
    for (int i = 0; i < 2; ++i) {
      if (!input.down[i] && pressed[i]) {
        if (!cancel) {
          if (page == presetPage) {
            step(i == 0 ? -1 : 1);
          } else if (i == 0) {
            engaged = !engaged;
          } else if (auxAction == 0) {
            morphTargetB = !morphTargetB;
          } else if (auxAction == 1) {
            hold = !hold;
          }
        }
      }
      pressed[i] = input.down[i];
    }
    if (page != presetPage && auxAction == 2 && !cancel) hold = input.down[1];
    else if (auxAction == 0) hold = false;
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
      if (picked[i] && std::fabs(value - target) >= .002f) target = value;
      previous[i] = value;
    }

    for (int i = 0; i < 2; ++i) {
      const int value = input.toggles[i + 1];
      if (previousSwitch[i] != value && value >= 0 && value <= 2) {
        switches[bank * 2 + i] = value;
      }
      previousSwitch[i] = value;
    }

    const float morphRates[3] = {3.2f, 1.25f, 0.5f};
    const float morphTarget = morphTargetB ? 1.f : 0.f;
    const float stepAmt = dt * morphRates[std::clamp(switches[3], 0, 2)];
    if (morphAmount < morphTarget) morphAmount = std::min(morphTarget, morphAmount + stepAmt);
    else if (morphAmount > morphTarget) morphAmount = std::max(morphTarget, morphAmount - stepAmt);

    sync();
  }

  bool leftLight() const {
    return page == presetPage || (pickupFlash > 0 ? !engaged : engaged);
  }

  bool rightLight() const {
    if (page == presetPage) {
      return presetFlash > .22f || (wrapped && presetFlash > 0 && presetFlash <= .11f);
    }
    return switches[2] == 0 ? (morphAmount > 0.05f) : hold;
  }

 private:
  bool anchor = true, cancel = false, pressed[2]{};
  float previous[6]{}, origin[6]{};
  int previousSwitch[2]{};

  void sync() {
    float cur[6];
    for (int i = 0; i < 6; ++i) cur[i] = fb::mix(knobs[0][i], knobs[1][i], morphAmount);
    p.space   = cur[0];
    p.dwell   = cur[1];
    p.mix     = cur[2];
    p.filter  = cur[3];
    p.rate    = cur[4];
    p.depth   = cur[5];
    p.mode    = switches[0];
    p.wave    = switches[1];
    p.auxMode = switches[2];
    p.on      = engaged;
    p.hold    = hold;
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

} // namespace strings_space
