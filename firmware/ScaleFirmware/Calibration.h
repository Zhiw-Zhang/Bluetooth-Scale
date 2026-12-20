#pragma once

#include <optional>

#include "Weighing.h"

namespace scale {

// Initial limits for the V2.1 board. Refine from the assembled scale's noise.
constexpr uint32_t kCalibrationSettleMs = 500;
constexpr uint32_t kCalibrationTimeoutMs = 10000;
constexpr uint8_t kCalibrationSampleCount = 20;
constexpr int32_t kCalibrationStabilityCodes = 512;
constexpr int32_t kCalibrationMinimumSpanCodes = 4096;

struct SavedCalibration {
  CalibrationPoints points;
  uint16_t revision;
  CalibrationTable table = makeTwoPointTable(points);
};

constexpr bool isValidSavedCalibration(CalibrationPoints points) {
  if (!isValidCalibrationPoints(points)) {
    return false;
  }
  const int32_t span = points.referenceCode - points.zeroCode;
  return span >= kCalibrationMinimumSpanCodes || span <= -kCalibrationMinimumSpanCodes;
}

constexpr bool isValidSavedTable(const CalibrationTable& table) {
  if (!isValidCalibrationTable(table)) {
    return false;
  }
  const int32_t totalSpan = table.points[table.count - 1].code - table.points[0].code;
  return totalSpan >= kCalibrationMinimumSpanCodes || totalSpan <= -kCalibrationMinimumSpanCodes;
}

constexpr std::optional<CalibrationTable> upsertCalibrationPoint(
    const CalibrationTable& current, CalibrationPoint added) {
  if (!isValidCalibrationTable(current) || added.grams == 0 || added.grams > kMaxGrams ||
      !isUsableAdcCode(added.code)) {
    return std::nullopt;
  }
  CalibrationTable next = current;
  // Replace existing point if same mass, otherwise insert in sorted mass order.
  bool replaced = false;
  for (uint8_t i = 1; i < next.count; ++i) {
    if (next.points[i].grams == added.grams) {
      next.points[i].code = added.code;
      replaced = true;
      break;
    }
  }
  if (!replaced) {
    if (next.count >= kMaxCalibrationPoints) {
      return std::nullopt;
    }
    uint8_t pos = next.count;
    while (pos > 1 && next.points[pos - 1].grams > added.grams) {
      next.points[pos] = next.points[pos - 1];
      --pos;
    }
    next.points[pos] = added;
    ++next.count;
  }
  if (!isValidSavedTable(next)) {
    return std::nullopt;
  }
  return next;
}

template <typename Store>
class CalibrationController {
 public:
  constexpr CalibrationController(Store& store, Weighing& weighing)
      : store_(store), weighing_(weighing) {}

  constexpr void restore() {
    const auto saved = store_.load();
    if (!saved) {
      return;
    }
    const CalibrationTable table = saved->table.count >= 2 ? saved->table : makeTwoPointTable(saved->points);
    if (isValidSavedTable(table) && weighing_.setCalibrationTable(table)) {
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
    if (command.operation == CalibrationOperation::Tare) {
      if (command.referenceGrams == 1) {
        weighing_.clearTare();
        return result(command, CalibrationStatus::Succeeded);
      }
      const bool ok = weighing_.tare();
      return result(command, ok ? CalibrationStatus::Succeeded : CalibrationStatus::Unavailable);
    }
    if (command.operation == CalibrationOperation::SetRangeMode) {
      weighing_.setRangeMode(static_cast<RangeMode>(command.referenceGrams));
      return result(command, CalibrationStatus::Succeeded);
    }
    if (command.operation == CalibrationOperation::SetRecipeTarget) {
      return result(command, CalibrationStatus::Succeeded);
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
    if (command.operation == CalibrationOperation::AddCalibrationPoint && !hasCalibration_) {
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

    CalibrationTable nextTable{};
    if (pending_->operation == CalibrationOperation::CaptureReference) {
      const CalibrationPoints points{*zeroCode_, mean, pending_->referenceGrams};
      if (!isValidSavedCalibration(points)) {
        return finish(CalibrationStatus::SpanTooSmall);
      }
      nextTable = makeTwoPointTable(points);
    } else if (pending_->operation == CalibrationOperation::AddCalibrationPoint) {
      const auto updated = upsertCalibrationPoint(
          weighing_.calibrationTable(), CalibrationPoint{mean, pending_->referenceGrams});
      if (!updated) {
        return finish(CalibrationStatus::SpanTooSmall);
      }
      nextTable = *updated;
    } else {
      return finish(CalibrationStatus::Unavailable);
    }

    if (!canCommit()) {
      disconnect();
      return std::nullopt;
    }
    const auto nextRevision = static_cast<uint16_t>(revision_ + 1);
    const SavedCalibration record{nextTable.baseTwoPoint(), nextRevision, nextTable};
    if (!store_.save(record)) {
      return finish(CalibrationStatus::StorageError);
    }

    weighing_.setCalibrationTable(nextTable);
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
