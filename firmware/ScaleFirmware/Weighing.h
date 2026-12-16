#pragma once

#include <algorithm>
#include <cstdint>

#include "AdcSampling.h"
#include "ScaleProtocol.h"

namespace scale {

struct CalibrationPoints {
  int32_t zeroCode;
  int32_t referenceCode;
  uint16_t referenceGrams;
};

constexpr CalibrationPoints kSimulatedCalibration{32, 120032, 1000};

struct WeightReading {
  WeightStatus status = WeightStatus::Unavailable;
  int64_t filteredMilligrams = 0;
  int16_t grams = 0;
};

constexpr bool isUsableAdcCode(int32_t code) {
  return code > -8388608 && code < 8388607;
}

constexpr bool isValidCalibrationPoints(CalibrationPoints points) {
  return isUsableAdcCode(points.zeroCode) && isUsableAdcCode(points.referenceCode) &&
         points.zeroCode != points.referenceCode &&
         points.referenceGrams != 0 && points.referenceGrams <= kMaxGrams;
}

class Weighing {
 public:
  constexpr const WeightReading& reading() const { return reading_; }

  constexpr bool setCalibration(CalibrationPoints points) {
    if (!isValidCalibrationPoints(points)) {
      return false;
    }

    calibration_ = points;
    resetReading();
    return true;
  }

  constexpr const WeightReading& update(SampleStatus status, const RawSample& sample) {
    if (status == SampleStatus::Waiting) {
      return reading_;
    }
    if (status != SampleStatus::Ready || !isUsableAdcCode(sample.code)) {
      resetReading();
      return reading_;
    }
    if (calibration_.referenceGrams == 0) {
      reading_ = {WeightStatus::NeedsCalibration};
      return reading_;
    }

    reading_ = convert(filter(sample.code));
    return reading_;
  }

 private:
  constexpr void resetReading() {
    sampleCount_ = 0;
    reading_ = {};
  }

  constexpr int32_t filter(int32_t code) {
    recentCodes_[0] = recentCodes_[1];
    recentCodes_[1] = recentCodes_[2];
    recentCodes_[2] = code;
    if (sampleCount_ < 3) {
      ++sampleCount_;
    }
    if (sampleCount_ < 3) {
      return code;
    }
    return std::clamp(code, std::min(recentCodes_[0], recentCodes_[1]),
                      std::max(recentCodes_[0], recentCodes_[1]));
  }

  constexpr WeightReading convert(int32_t code) const {
    int64_t numerator = static_cast<int64_t>(code - calibration_.zeroCode) * calibration_.referenceGrams;
    int32_t span = calibration_.referenceCode - calibration_.zeroCode;
    if (span < 0) {
      numerator = -numerator;
      span = -span;
    }

    // Compare the exact ratio before converting to milligrams or rounding.
    const int64_t magnitude = numerator < 0 ? -numerator : numerator;
    const bool overRange = magnitude > static_cast<int64_t>(kMaxGrams) * span;
    const int64_t milligrams = (numerator * 1000) / span;
    if (overRange) {
      return {WeightStatus::OverRange, milligrams};
    }

    const int64_t roundedMagnitude = (magnitude + span / 2) / span;
    const int64_t grams = numerator < 0 ? -roundedMagnitude : roundedMagnitude;
    return {WeightStatus::Valid, milligrams, static_cast<int16_t>(grams)};
  }

  CalibrationPoints calibration_{};
  int32_t recentCodes_[3]{};
  uint8_t sampleCount_ = 0;
  WeightReading reading_{};
};

}  // namespace scale
