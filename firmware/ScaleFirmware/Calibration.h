#pragma once

#include <optional>

#include "Weighing.h"

namespace scale {

// Initial limits for the V1.3 board. Refine from the assembled scale's noise.
constexpr uint32_t kCalibrationSettleMs = 500;
constexpr uint32_t kCalibrationTimeoutMs = 10000;
constexpr uint8_t kCalibrationSampleCount = 20;
constexpr int32_t kCalibrationStabilityCodes = 512;
constexpr int32_t kCalibrationMinimumSpanCodes = 4096;

struct SavedCalibration {
  CalibrationPoints points;
  uint16_t revision;
};

constexpr bool isValidSavedCalibration(CalibrationPoints points) {
  if (!isValidCalibrationPoints(points)) {
    return false;
  }
  const int32_t span = points.referenceCode - points.zeroCode;
  return span >= kCalibrationMinimumSpanCodes || span <= -kCalibrationMinimumSpanCodes;
}

template <typename Store>
class CalibrationController {
 public:
  constexpr CalibrationController(Store& store, Weighing& weighing)
      : store_(store), weighing_(weighing) {}

  constexpr void restore() {
    const auto saved = store_.load();
    if (saved && isValidSavedCalibration(saved->points) && weighing_.setCalibration(saved->points)) {
      hasCalibration_ = true;
      revision_ = saved->revision;
    }
  }

  constexpr CalibrationResult snapshot() const {
    return result({}, CalibrationStatus::Idle);
  }

  constexpr void disconnect() {
    pending_.reset();
    zeroCode_.reset();
  }

  constexpr std::optional<CalibrationResult> handleCommand(CalibrationCommand command, uint32_t nowMs) {
    if (!isValidCalibrationCommand(command)) {
      return std::nullopt;
    }
    if (command.operation == CalibrationOperation::Cancel) {
      disconnect();
      return result(command, CalibrationStatus::Canceled);
    }
    if (pending_) {
      const bool repeated = pending_->requestId == command.requestId &&
                            pending_->operation == command.operation &&
                            pending_->referenceGrams == command.referenceGrams;
      return result(command, repeated ? CalibrationStatus::Sampling : CalibrationStatus::Busy);
    }
    if (command.operation == CalibrationOperation::CaptureReference && !zeroCode_) {
      return result(command, CalibrationStatus::ZeroRequired);
    }
    if (command.operation == CalibrationOperation::CaptureZero) {
      zeroCode_.reset();
    }
    pending_ = command;
    startedAtMs_ = nowMs;
    lastSampleElapsedMs_ = 0;
    sampleCount_ = 0;
    sawValidSample_ = false;
    return result(command, CalibrationStatus::Sampling);
  }

  // Called by the same loop that dispatches commands and disconnects.
  constexpr std::optional<CalibrationResult> update(
      SampleStatus status, const RawSample& sample, uint32_t nowMs) {
    return update(status, sample, nowMs, [] { return true; });
  }

  template <typename CanCommit>
  constexpr std::optional<CalibrationResult> update(
      SampleStatus status, const RawSample& sample, uint32_t nowMs, CanCommit canCommit) {
    if (!pending_) {
      return std::nullopt;
    }
    if (status != SampleStatus::Waiting &&
        (status != SampleStatus::Ready || !isUsableAdcCode(sample.code))) {
      return finish(CalibrationStatus::Unavailable);
    }
    const uint32_t elapsed = nowMs - startedAtMs_;
    if (elapsed >= kCalibrationTimeoutMs) {
      return finish(sawValidSample_ ? CalibrationStatus::Unstable : CalibrationStatus::Unavailable);
    }
    if (status != SampleStatus::Ready) {
      return std::nullopt;
    }
    const uint32_t sampleElapsed = sample.capturedAtMs - startedAtMs_;
    if (sampleElapsed > elapsed) {
      return std::nullopt;
    }
    sawValidSample_ = true;
    if (sampleElapsed < kCalibrationSettleMs || sampleElapsed <= lastSampleElapsedMs_) {
      return std::nullopt;
    }

    lastSampleElapsedMs_ = sampleElapsed;
    collect(sample.code);
    if (sampleCount_ < kCalibrationSampleCount) {
      return std::nullopt;
    }

    const int32_t adjustment = sampleSum_ < 0 ? -sampleCount_ / 2 : sampleCount_ / 2;
    const int32_t mean = (sampleSum_ + adjustment) / sampleCount_;
    if (pending_->operation == CalibrationOperation::CaptureZero) {
      zeroCode_ = mean;
      return finish(CalibrationStatus::Succeeded);
    }

    const CalibrationPoints points{*zeroCode_, mean, pending_->referenceGrams};
    if (!isValidSavedCalibration(points)) {
      return finish(CalibrationStatus::SpanTooSmall);
    }
    if (!canCommit()) {
      disconnect();
      return std::nullopt;
    }
    const auto nextRevision = static_cast<uint16_t>(revision_ + 1);
    if (!store_.save({points, nextRevision})) {
      return finish(CalibrationStatus::StorageError);
    }

    weighing_.setCalibration(points);
    hasCalibration_ = true;
    revision_ = nextRevision;
    zeroCode_.reset();
    return finish(CalibrationStatus::Succeeded);
  }

 private:
  constexpr void collect(int32_t code) {
    if (sampleCount_ == 0 || code > minimum_ + kCalibrationStabilityCodes ||
        code < maximum_ - kCalibrationStabilityCodes) {
      minimum_ = maximum_ = code;
      sampleSum_ = code;
      sampleCount_ = 1;
      return;
    }
    minimum_ = std::min(minimum_, code);
    maximum_ = std::max(maximum_, code);
    sampleSum_ += code;
    ++sampleCount_;
  }

  constexpr CalibrationResult result(CalibrationCommand command, CalibrationStatus status) const {
    return {command.operation, status, zeroCode_.has_value(), hasCalibration_, command.requestId, revision_};
  }

  constexpr CalibrationResult finish(CalibrationStatus status) {
    const auto response = result(*pending_, status);
    pending_.reset();
    return response;
  }

  Store& store_;
  Weighing& weighing_;
  std::optional<CalibrationCommand> pending_;
  std::optional<int32_t> zeroCode_;
  uint32_t startedAtMs_ = 0;
  uint32_t lastSampleElapsedMs_ = 0;
  int32_t minimum_ = 0;
  int32_t maximum_ = 0;
  int32_t sampleSum_ = 0;
  uint8_t sampleCount_ = 0;
  bool sawValidSample_ = false;
  bool hasCalibration_ = false;
  uint16_t revision_ = 0;
};

}  // namespace scale
