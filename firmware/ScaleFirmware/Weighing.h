#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

#include "AdcSampling.h"
#include "ScaleProtocol.h"

namespace scale {

constexpr uint8_t kMaxCalibrationPoints = 5;
constexpr int64_t kAutoZeroLimitMilligrams = 1000LL * 1000LL;  // +-10% F.S (1000 g)
constexpr int64_t kAutoIntervalHighThresholdMg = 3050LL * 1000LL;
constexpr int64_t kAutoIntervalLowThresholdMg = 2950LL * 1000LL;
constexpr int64_t kStepResetThresholdMg = 15LL * 1000LL;  // Fast step response above 15 g
// GB/T 7722 style automatic zero-tracking: tracks slow thermal drift strictly within +-0.45 g
// (below half of a 1 g division so real small objects >= 1 g are never tracked away).
constexpr int64_t kZeroTrackBandMg = 450;
constexpr int64_t kZeroTrackStepMg = 150;
constexpr int64_t kZeroTrackMaxTotalMg = 2000;
constexpr uint8_t kZeroTrackIntervalSamples = 10;

struct CalibrationPoints {
  int32_t zeroCode;
  int32_t referenceCode;
  uint16_t referenceGrams;
};

struct CalibrationPoint {
  int32_t code = 0;
  uint16_t grams = 0;
};

struct CalibrationTable {
  uint8_t count = 0;  // 0 = uncalibrated; 2..5 = valid sorted points starting at grams==0
  std::array<CalibrationPoint, kMaxCalibrationPoints> points{};

  constexpr CalibrationPoints baseTwoPoint() const {
    if (count < 2) {
      return {};
    }
    return {points[0].code, points[count - 1].code, points[count - 1].grams};
  }
};

constexpr CalibrationPoints kSimulatedCalibration{32, 120032, 1000};

struct WeightReading {
  WeightStatus status = WeightStatus::Unavailable;
  int64_t filteredMilligrams = 0;
  int16_t grams = 0;
  int16_t displayGrams = 0;
  uint8_t activeStepGrams = 5;
  bool stable = false;
};

constexpr bool isUsableAdcCode(int32_t code) {
  return code > -8388608 && code < 8388607;
}

constexpr bool isValidCalibrationPoints(CalibrationPoints points) {
  return isUsableAdcCode(points.zeroCode) && isUsableAdcCode(points.referenceCode) &&
         points.zeroCode != points.referenceCode &&
         points.referenceGrams != 0 && points.referenceGrams <= kMaxGrams;
}

constexpr CalibrationTable makeTwoPointTable(CalibrationPoints points) {
  CalibrationTable table{};
  if (!isValidCalibrationPoints(points)) {
    return table;
  }
  table.count = 2;
  table.points[0] = {points.zeroCode, 0};
  table.points[1] = {points.referenceCode, points.referenceGrams};
  return table;
}

constexpr bool isValidCalibrationTable(const CalibrationTable& table) {
  if (table.count < 2 || table.count > kMaxCalibrationPoints) {
    return false;
  }
  if (table.points[0].grams != 0 || !isUsableAdcCode(table.points[0].code)) {
    return false;
  }
  const int32_t totalSpan = table.points[table.count - 1].code - table.points[0].code;
  if (totalSpan == 0) {
    return false;
  }
  const bool ascendingCodes = totalSpan > 0;
  for (uint8_t i = 1; i < table.count; ++i) {
    if (!isUsableAdcCode(table.points[i].code) ||
        table.points[i].grams <= table.points[i - 1].grams ||
        table.points[i].grams > kMaxGrams) {
      return false;
    }
    const int32_t segSpan = table.points[i].code - table.points[i - 1].code;
    if (ascendingCodes ? (segSpan <= 0) : (segSpan >= 0)) {
      return false;
    }
  }
  return true;
}

class Weighing {
 public:
  constexpr const WeightReading& reading() const { return reading_; }
  constexpr RangeMode rangeMode() const { return rangeMode_; }
  constexpr bool isTared() const { return tared_; }
  constexpr int64_t tareMilligrams() const { return tareMilligrams_; }
  constexpr uint8_t calibrationPointCount() const { return table_.count; }
  constexpr const CalibrationTable& calibrationTable() const { return table_; }
  constexpr bool zeroTrackingEnabled() const { return zeroTrackingEnabled_; }
  constexpr void setZeroTrackingEnabled(bool enabled) {
    zeroTrackingEnabled_ = enabled;
    zeroTrackStableStreak_ = 0;
  }
  constexpr int16_t zeroTrackMilligrams() const {
    return static_cast<int16_t>(std::clamp<int64_t>(zeroTrackMilligrams_, -kZeroTrackMaxTotalMg, kZeroTrackMaxTotalMg));
  }
  constexpr int32_t lastRawCode() const { return lastRawCode_; }
  constexpr bool lastRawValid() const { return lastRawValid_; }
  constexpr uint16_t noisePeakToPeakCodes() const { return noisePeakToPeakCodes_; }

  constexpr void setRangeMode(RangeMode mode) {
    if (rangeMode_ == mode) {
      return;
    }
    rangeMode_ = mode;
    if (mode == RangeMode::Precision1g) {
      activeStepGrams_ = 1;
    } else if (mode == RangeMode::Standard5g) {
      activeStepGrams_ = 5;
    } else {
      const int64_t mag = reading_.filteredMilligrams < 0 ? -reading_.filteredMilligrams
                                                          : reading_.filteredMilligrams;
      activeStepGrams_ = (mag >= kAutoIntervalHighThresholdMg) ? 5 : 1;
    }
    hasDisplayed_ = false;
    if (reading_.status == WeightStatus::Valid) {
      reading_.activeStepGrams = activeStepGrams_;
      reading_.displayGrams = applyDisplayHysteresis(reading_.filteredMilligrams);
    }
  }

  constexpr bool setCalibration(CalibrationPoints points) {
    return setCalibrationTable(makeTwoPointTable(points));
  }

  constexpr bool setCalibrationTable(const CalibrationTable& table) {
    if (!isValidCalibrationTable(table)) {
      return false;
    }
    table_ = table;
    bootZeroMilligrams_ = 0;
    tareMilligrams_ = 0;
    zeroTrackMilligrams_ = 0;
    zeroTrackStableStreak_ = 0;
    tared_ = false;
    autoZeroCompleted_ = false;
    resetReading();
    return true;
  }

  constexpr bool tare() {
    if (reading_.status != WeightStatus::Valid && reading_.status != WeightStatus::OverRange) {
      return false;
    }
    const int64_t zeroedMg = lastGrossMilligrams_ - bootZeroMilligrams_;
    const int64_t absZeroed = zeroedMg < 0 ? -zeroedMg : zeroedMg;
    if (absZeroed > static_cast<int64_t>(kMaxGrams) * 1000LL) {
      return false;
    }
    tareMilligrams_ = zeroedMg;
    zeroTrackMilligrams_ = 0;
    zeroTrackStableStreak_ = 0;
    tared_ = true;
    hasDisplayed_ = false;
    reading_.filteredMilligrams = 0;
    reading_.grams = 0;
    reading_.displayGrams = 0;
    reading_.status = WeightStatus::Valid;
    return true;
  }

  constexpr void clearTare() {
    tareMilligrams_ = 0;
    zeroTrackMilligrams_ = 0;
    zeroTrackStableStreak_ = 0;
    tared_ = false;
    hasDisplayed_ = false;
  }

  // GB/T 7722 power-on auto-zero within +-10% F.S (+-1000 g) once stable after boot.
  constexpr bool tryBootAutoZero() {
    if (autoZeroCompleted_ || table_.count < 2 || reading_.status != WeightStatus::Valid || !reading_.stable) {
      return false;
    }
    autoZeroCompleted_ = true;
    const int64_t gross = lastGrossMilligrams_;
    const int64_t absGross = gross < 0 ? -gross : gross;
    if (absGross > 0 && absGross <= kAutoZeroLimitMilligrams) {
      bootZeroMilligrams_ = gross;
      tareMilligrams_ = 0;
      zeroTrackMilligrams_ = 0;
      zeroTrackStableStreak_ = 0;
      tared_ = false;
      hasDisplayed_ = false;
      return true;
    }
    return false;
  }

  constexpr const WeightReading& update(SampleStatus status, const RawSample& sample) {
    if (status == SampleStatus::Waiting) {
      return reading_;
    }
    if (status != SampleStatus::Ready || !isUsableAdcCode(sample.code)) {
      lastRawValid_ = false;
      resetReading();
      return reading_;
    }
    lastRawCode_ = sample.code;
    lastRawValid_ = true;
    if (table_.count < 2) {
      reading_ = {WeightStatus::NeedsCalibration, 0, 0, 0, activeStepGrams_, false};
      return reading_;
    }

    const int32_t med = medianFilter(sample.code);
    const int32_t smooth = adaptiveAverage(med);
    reading_ = convert(smooth);
    return reading_;
  }

 private:
  constexpr void resetReading() {
    medianCount_ = 0;
    avgCount_ = 0;
    avgIndex_ = 0;
    noisePeakToPeakCodes_ = 0;
    zeroTrackStableStreak_ = 0;
    hasDisplayed_ = false;
    reading_ = {WeightStatus::Unavailable, 0, 0, 0, activeStepGrams_, false};
  }

  constexpr int32_t medianFilter(int32_t code) {
    recentCodes_[0] = recentCodes_[1];
    recentCodes_[1] = recentCodes_[2];
    recentCodes_[2] = code;
    if (medianCount_ < 3) {
      ++medianCount_;
    }
    if (medianCount_ < 3) {
      return code;
    }
    return std::clamp(code, std::min(recentCodes_[0], recentCodes_[1]),
                      std::max(recentCodes_[0], recentCodes_[1]));
  }

  constexpr int32_t stepThresholdCodes() const {
    if (table_.count < 2) {
      return 1;
    }
    int64_t span = table_.points[table_.count - 1].code - table_.points[0].code;
    if (span < 0) span = -span;
    const int64_t maxRefGrams = table_.points[table_.count - 1].grams;
    // 15 g step in ADC codes (minimum 15 codes so coarse test calibrations still fast-step cleanly).
    const int64_t threshold = (span * 15LL) / maxRefGrams;
    return static_cast<int32_t>(threshold < 15 ? 15 : threshold);
  }

  constexpr uint8_t targetAverageDepth() const {
    if (rangeMode_ == RangeMode::Precision1g) {
      return 8;
    }
    if (rangeMode_ == RangeMode::Standard5g) {
      return 4;
    }
    return activeStepGrams_ == 1 ? 8 : 4;
  }

  constexpr int32_t adaptiveAverage(int32_t code) {
    if (avgCount_ > 0) {
      int64_t prevSum = 0;
      for (uint8_t i = 0; i < avgCount_; ++i) {
        prevSum += avgWindow_[i];
      }
      const int32_t prevMean = static_cast<int32_t>(prevSum / avgCount_);
      const int64_t diff = static_cast<int64_t>(code) - prevMean;
      const int64_t absDiff = diff < 0 ? -diff : diff;
      if (absDiff > stepThresholdCodes()) {
        // Large load step (> 15 g): flush smoothing history immediately for fast response.
        avgCount_ = 0;
        avgIndex_ = 0;
      }
    }

    const uint8_t depth = targetAverageDepth();
    if (avgCount_ > depth) {
      // Mode switched from deeper window (8) to faster window (4): keep latest samples.
      std::array<int32_t, 8> trimmed{};
      for (uint8_t i = 0; i < depth; ++i) {
        const uint8_t src = static_cast<uint8_t>((avgIndex_ + avgCount_ - depth + i) % avgCount_);
        trimmed[i] = avgWindow_[src];
      }
      avgWindow_ = trimmed;
      avgCount_ = depth;
      avgIndex_ = 0;
    }

    if (avgCount_ < depth) {
      avgWindow_[avgCount_++] = code;
      avgIndex_ = avgCount_ % depth;
    } else {
      avgWindow_[avgIndex_] = code;
      avgIndex_ = static_cast<uint8_t>((avgIndex_ + 1) % depth);
    }

    int64_t sum = 0;
    int32_t minCode = avgWindow_[0];
    int32_t maxCode = avgWindow_[0];
    for (uint8_t i = 0; i < avgCount_; ++i) {
      sum += avgWindow_[i];
      minCode = std::min(minCode, avgWindow_[i]);
      maxCode = std::max(maxCode, avgWindow_[i]);
    }
    const int64_t half = sum < 0 ? -static_cast<int64_t>(avgCount_ / 2) : static_cast<int64_t>(avgCount_ / 2);
    const int32_t mean = static_cast<int32_t>((sum + half) / avgCount_);

    // Stable when at least 3 samples exist and window spread is within ~1.5 g (or 15 codes).
    const int64_t spread = static_cast<int64_t>(maxCode) - static_cast<int64_t>(minCode);
    noisePeakToPeakCodes_ = static_cast<uint16_t>(std::clamp<int64_t>(spread, 0, 65535));
    const int32_t stableThreshold = std::max<int32_t>(2, stepThresholdCodes() / 10);
    lastStable_ = (avgCount_ >= 3) && (spread <= stableThreshold);
    return mean;
  }

  constexpr void updateActiveStep(int64_t netMilligrams) {
    if (rangeMode_ == RangeMode::Precision1g) {
      activeStepGrams_ = 1;
    } else if (rangeMode_ == RangeMode::Standard5g) {
      activeStepGrams_ = 5;
    } else {
      const int64_t mag = netMilligrams < 0 ? -netMilligrams : netMilligrams;
      if (activeStepGrams_ == 1 && mag >= kAutoIntervalHighThresholdMg) {
        activeStepGrams_ = 5;
        hasDisplayed_ = false;
      } else if (activeStepGrams_ == 5 && mag <= kAutoIntervalLowThresholdMg) {
        activeStepGrams_ = 1;
        hasDisplayed_ = false;
      }
    }
  }

  constexpr int16_t applyDisplayHysteresis(int64_t netMilligrams) {
    const int64_t stepMg = static_cast<int64_t>(activeStepGrams_) * 1000LL;
    const int64_t halfStepMg = stepMg / 2;
    const int64_t hystMg = (activeStepGrams_ == 1) ? 400LL : 1500LL;
    if (hasDisplayed_) {
      const int64_t currentCenterMg = static_cast<int64_t>(lastDisplayGrams_) * 1000LL;
      const int64_t delta = netMilligrams - currentCenterMg;
      const int64_t absDelta = delta < 0 ? -delta : delta;
      if (absDelta < (halfStepMg + hystMg)) {
        return lastDisplayGrams_;
      }
    }
    const int64_t mag = netMilligrams < 0 ? -netMilligrams : netMilligrams;
    const int64_t steps = (mag + halfStepMg) / stepMg;
    const int64_t rounded = (netMilligrams < 0 ? -steps : steps) * activeStepGrams_;
    lastDisplayGrams_ = static_cast<int16_t>(std::clamp<int64_t>(rounded, -kMaxGrams, kMaxGrams));
    hasDisplayed_ = true;
    return lastDisplayGrams_;
  }

  constexpr WeightReading convert(int32_t code) {
    // Select piecewise segment [idx, idx+1] in sorted calibration table.
    const bool ascending = table_.points[table_.count - 1].code > table_.points[0].code;
    uint8_t seg = 0;
    for (uint8_t i = 1; i + 1 < table_.count; ++i) {
      if (ascending ? (code >= table_.points[i].code) : (code <= table_.points[i].code)) {
        seg = i;
      } else {
        break;
      }
    }

    const CalibrationPoint p0 = table_.points[seg];
    const CalibrationPoint p1 = table_.points[seg + 1];
    int64_t dCode = static_cast<int64_t>(code) - p0.code;
    int64_t span = static_cast<int64_t>(p1.code) - p0.code;
    const int64_t dGrams = static_cast<int64_t>(p1.grams) - p0.grams;
    if (span < 0) {
      dCode = -dCode;
      span = -span;
    }

    // Exact numerator in grams*span for gross weight: (p0.grams * span + dCode * dGrams) / span
    const int64_t grossNumGrams = static_cast<int64_t>(p0.grams) * span + dCode * dGrams;
    const int64_t grossMilligrams = (grossNumGrams * 1000LL) / span;
    lastGrossMilligrams_ = grossMilligrams;

    // Apply boot-zero + tare + slow zero-tracking offset in milligram space so piecewise segments follow true pan load.
    int64_t totalOffsetMg = bootZeroMilligrams_ + tareMilligrams_ + zeroTrackMilligrams_;
    int64_t netNumMg = grossNumGrams * 1000LL - totalOffsetMg * span;
    int64_t netMilligrams = netNumMg / span;

    if (zeroTrackingEnabled_ && lastStable_) {
      const int64_t absNet = netMilligrams < 0 ? -netMilligrams : netMilligrams;
      if (absNet > 0 && absNet <= kZeroTrackBandMg) {
        if (++zeroTrackStableStreak_ >= kZeroTrackIntervalSamples) {
          zeroTrackStableStreak_ = 0;
          const int64_t delta = std::clamp<int64_t>(netMilligrams, -kZeroTrackStepMg, kZeroTrackStepMg);
          const int64_t nextTrack = std::clamp<int64_t>(
              zeroTrackMilligrams_ + delta, -kZeroTrackMaxTotalMg, kZeroTrackMaxTotalMg);
          if (nextTrack != zeroTrackMilligrams_) {
            zeroTrackMilligrams_ = nextTrack;
            totalOffsetMg = bootZeroMilligrams_ + tareMilligrams_ + zeroTrackMilligrams_;
            netNumMg = grossNumGrams * 1000LL - totalOffsetMg * span;
            netMilligrams = netNumMg / span;
          }
        }
      } else {
        zeroTrackStableStreak_ = 0;
      }
    } else {
      zeroTrackStableStreak_ = 0;
    }

    const int64_t magNumMg = netNumMg < 0 ? -netNumMg : netNumMg;
    const bool overRange = magNumMg > static_cast<int64_t>(kMaxGrams) * 1000LL * span;
    if (overRange) {
      hasDisplayed_ = false;
      return {WeightStatus::OverRange, netMilligrams, 0, 0, activeStepGrams_, lastStable_};
    }

    const int64_t roundedMagGrams = (magNumMg + (500LL * span)) / (1000LL * span);
    const int16_t grams = static_cast<int16_t>(netNumMg < 0 ? -roundedMagGrams : roundedMagGrams);
    updateActiveStep(netMilligrams);
    const int16_t disp = applyDisplayHysteresis(netMilligrams);
    return {WeightStatus::Valid, netMilligrams, grams, disp, activeStepGrams_, lastStable_};
  }

  CalibrationTable table_{};
  RangeMode rangeMode_ = RangeMode::Standard5g;
  uint8_t activeStepGrams_ = 5;
  int32_t recentCodes_[3]{};
  uint8_t medianCount_ = 0;
  std::array<int32_t, 8> avgWindow_{};
  uint8_t avgCount_ = 0;
  uint8_t avgIndex_ = 0;
  int64_t bootZeroMilligrams_ = 0;
  int64_t tareMilligrams_ = 0;
  int64_t zeroTrackMilligrams_ = 0;
  int64_t lastGrossMilligrams_ = 0;
  int32_t lastRawCode_ = 0;
  uint16_t noisePeakToPeakCodes_ = 0;
  uint8_t zeroTrackStableStreak_ = 0;
  int16_t lastDisplayGrams_ = 0;
  bool zeroTrackingEnabled_ = true;
  bool lastRawValid_ = false;
  bool tared_ = false;
  bool autoZeroCompleted_ = false;
  bool hasDisplayed_ = false;
  bool lastStable_ = false;
  WeightReading reading_{};
};

}  // namespace scale
