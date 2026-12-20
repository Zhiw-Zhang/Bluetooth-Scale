#pragma once

#include <Arduino.h>
#include <cstdlib>
#include <cstring>

#include "Calibration.h"
#include "RecipeAlert.h"

namespace scale {

class SimulationCalibrationConsole {
 public:
  template <typename Controller>
  std::optional<CalibrationResult> poll(Controller& controller, SimulatedAdc& adc,
                                        RecipeAlertController& recipe,
                                        uint32_t nowMs, bool allowCalibration) {
    for (uint8_t i = 0; i < sizeof(line_) && Serial.available(); ++i) {
      const auto ch = static_cast<char>(Serial.read());
      if (ch == '\r') {
        continue;
      }
      if (ch == '\n') {
        line_[length_] = '\0';
        const bool validLine = !discard_ && length_ != 0;
        length_ = 0;
        discard_ = false;
        if (validLine) {
          return handleLine(controller, adc, recipe, nowMs, allowCalibration);
        }
      } else if (length_ < sizeof(line_) - 1) {
        line_[length_++] = ch;
      } else {
        discard_ = true;
      }
    }
    return std::nullopt;
  }

 private:
  static bool parseNumber(const char* first, long min, long max, long& value) {
    char* end = nullptr;
    value = std::strtol(first, &end, 10);
    return end != first && *end == '\0' && value >= min && value <= max;
  }

  template <typename Controller>
  std::optional<CalibrationResult> handleLine(Controller& controller, SimulatedAdc& adc,
                                              RecipeAlertController& recipe,
                                              uint32_t nowMs, bool allowCalibration) {
    long value = 0;
    if (std::strcmp(line_, "status") == 0) {
      return controller.snapshot();
    }
    if (std::strncmp(line_, "raw ", 4) == 0 && parseNumber(line_ + 4, -8388608, 8388607, value)) {
      adc.holdRawCode(static_cast<int32_t>(value));
      return std::nullopt;
    }
    if (std::strcmp(line_, "tare") == 0) {
      return controller.handleCommand({CalibrationOperation::Tare, nextRequest(), 0}, nowMs);
    }
    if (std::strcmp(line_, "untare") == 0) {
      return controller.handleCommand({CalibrationOperation::Tare, nextRequest(), 1}, nowMs);
    }
    if (std::strncmp(line_, "mode ", 5) == 0 && parseNumber(line_ + 5, 0, 2, value)) {
      return controller.handleCommand({CalibrationOperation::SetRangeMode, nextRequest(),
                                       static_cast<uint16_t>(value)}, nowMs);
    }
    if (std::strncmp(line_, "recipe ", 7) == 0 && parseNumber(line_ + 7, 0, kMaxGrams, value)) {
      recipe.setTarget(static_cast<uint16_t>(value));
      return controller.handleCommand({CalibrationOperation::SetRecipeTarget, nextRequest(),
                                       static_cast<uint16_t>(value)}, nowMs);
    }
    if (!allowCalibration) {
      Serial.println("# BLE session owns calibration");
      return std::nullopt;
    }
    if (std::strcmp(line_, "zero") == 0) {
      return controller.handleCommand({CalibrationOperation::CaptureZero, nextRequest(), 0}, nowMs);
    }
    if (std::strncmp(line_, "ref ", 4) == 0 && parseNumber(line_ + 4, 1, kMaxGrams, value)) {
      return controller.handleCommand({CalibrationOperation::CaptureReference, nextRequest(),
                                       static_cast<uint16_t>(value)}, nowMs);
    }
    if (std::strncmp(line_, "addref ", 7) == 0 && parseNumber(line_ + 7, 1, kMaxGrams, value)) {
      return controller.handleCommand({CalibrationOperation::AddCalibrationPoint, nextRequest(),
                                       static_cast<uint16_t>(value)}, nowMs);
    }
    if (std::strcmp(line_, "cancel") == 0) {
      return controller.handleCommand({CalibrationOperation::Cancel, nextRequest(), 0}, nowMs);
    }
    Serial.println("# simulation commands: raw <code>, zero, ref <g>, addref <g>, tare, untare, mode 0|1|2, recipe <g>, cancel, status");
    return std::nullopt;
  }

  uint16_t nextRequest() {
    if (++request_ == 0) {
      ++request_;
    }
    return request_;
  }

  char line_[28]{};
  uint8_t length_ = 0;
  uint16_t request_ = 0;
  bool discard_ = false;
};

}  // namespace scale
