#pragma once

#include <algorithm>
#include <cstdint>

#include "ScaleProtocol.h"

namespace scale {

enum class RecipeCueEvent : uint8_t {
  None = 0,
  Approaching = 1,
  Reached = 2,
  OverTarget = 3,
};

struct RecipeUpdate {
  RecipeAlertState state = RecipeAlertState::Inactive;
  RecipeCueEvent cue = RecipeCueEvent::None;
  bool stateChanged = false;
};

// Edge-triggered recipe dosing alert state machine with anti-repeat hysteresis.
class RecipeAlertController {
 public:
  constexpr uint16_t targetGrams() const { return targetGrams_; }
  constexpr RecipeAlertState state() const { return state_; }
  constexpr bool active() const { return targetGrams_ != 0; }

  constexpr void setTarget(uint16_t targetGrams) {
    targetGrams_ = targetGrams <= kMaxGrams ? targetGrams : 0;
    state_ = targetGrams_ == 0 ? RecipeAlertState::Inactive : RecipeAlertState::Below;
    approachingAlerted_ = false;
    reachedAlerted_ = false;
    overAlerted_ = false;
  }

  constexpr void reset() { setTarget(0); }

  constexpr RecipeUpdate update(WeightStatus status, int16_t grams, uint8_t activeStepGrams) {
    if (targetGrams_ == 0) {
      const bool changed = state_ != RecipeAlertState::Inactive;
      state_ = RecipeAlertState::Inactive;
      return {state_, RecipeCueEvent::None, changed};
    }
    if (status != WeightStatus::Valid) {
      return {state_, RecipeCueEvent::None, false};
    }

    const int32_t target = static_cast<int32_t>(targetGrams_);
    const int32_t tol = activeStepGrams <= 1 ? 2 : 5;
    const int32_t approachMin = std::max<int32_t>(target - 20, (target * 90) / 100);
    const int32_t rearmFloor = (target * 80) / 100;

    RecipeAlertState next = RecipeAlertState::Below;
    if (grams > target + tol) {
      next = RecipeAlertState::OverTarget;
    } else if (grams >= target - tol) {
      next = RecipeAlertState::Reached;
    } else if (grams >= approachMin) {
      next = RecipeAlertState::Approaching;
    }

    // Hysteresis re-arm: only re-arm audio cues when material is clearly removed.
    if (grams < rearmFloor) {
      approachingAlerted_ = false;
      reachedAlerted_ = false;
    }
    if (grams <= target) {
      overAlerted_ = false;
    }

    RecipeCueEvent cue = RecipeCueEvent::None;
    if (next == RecipeAlertState::Approaching && !approachingAlerted_) {
      approachingAlerted_ = true;
      cue = RecipeCueEvent::Approaching;
    } else if (next == RecipeAlertState::Reached && !reachedAlerted_) {
      reachedAlerted_ = true;
      approachingAlerted_ = true;  // Fast pour straight into target should not play approaching later.
      cue = RecipeCueEvent::Reached;
    } else if (next == RecipeAlertState::OverTarget && !overAlerted_) {
      overAlerted_ = true;
      cue = RecipeCueEvent::OverTarget;
    }

    const bool changed = next != state_;
    state_ = next;
    return {state_, cue, changed};
  }

 private:
  uint16_t targetGrams_ = 0;
  RecipeAlertState state_ = RecipeAlertState::Inactive;
  bool approachingAlerted_ = false;
  bool reachedAlerted_ = false;
  bool overAlerted_ = false;
};

}  // namespace scale
