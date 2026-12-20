#include "CalibrationRecord.h"

namespace {

using namespace scale;

struct MemoryStore {
  std::optional<CalibrationRecord> bytes;
  bool failWrites = false;
  unsigned writes = 0;

  constexpr std::optional<SavedCalibration> load() const {
    return bytes ? decodeCalibrationRecord(*bytes) : std::nullopt;
  }

  constexpr bool save(const SavedCalibration& saved) {
    ++writes;
    if (failWrites) {
      return false;
    }
    bytes = encodeCalibrationRecord(saved);
    return true;
  }
};

struct Rig {
  MemoryStore store;
  Weighing weighing;
  CalibrationController<MemoryStore> controller{store, weighing};

  constexpr auto sample(int32_t code, uint32_t at) {
    return controller.update(SampleStatus::Ready, {code, at}, at);
  }
};

constexpr bool reports(const std::optional<CalibrationResult>& result, CalibrationStatus status) {
  return result && result->status == status;
}

constexpr auto capture(Rig& rig, CalibrationCommand command, uint32_t start, int32_t code,
                       int32_t spread = 0) {
  const auto started = rig.controller.handleCommand(command, start);
  if (!reports(started, CalibrationStatus::Sampling)) {
    return started;
  }
  for (unsigned i = 0; i < 19; ++i) {
    if (rig.sample(code + (i % 2 ? spread : -spread), start + 500 + i * 100)) {
      return std::optional<CalibrationResult>{};
    }
  }
  return rig.sample(code + spread, start + 2400);
}

constexpr CalibrationCommand kZero{CalibrationOperation::CaptureZero, 1, 0};
constexpr CalibrationCommand kReference{CalibrationOperation::CaptureReference, 2, 1000};
constexpr CalibrationCommand kCancel{CalibrationOperation::Cancel, 3, 0};

constexpr bool completeCalibrationAndRestore() {
  Rig rig;
  rig.controller.restore();
  const auto boot = rig.controller.snapshot();
  if (boot.hasCalibration || boot.zeroCaptured || boot.revision != 0 ||
      !reports(rig.controller.handleCommand(kReference, 0), CalibrationStatus::ZeroRequired)) {
    return false;
  }
  const auto zero = capture(rig, kZero, 100, 0, 20);
  if (!reports(zero, CalibrationStatus::Succeeded) || !zero->zeroCaptured ||
      zero->hasCalibration || rig.store.writes != 0) {
    return false;
  }
  const auto reference = capture(rig, kReference, 3000, 120000, 20);
  const auto saved = rig.store.load();
  if (!reports(reference, CalibrationStatus::Succeeded) || reference->zeroCaptured ||
      !reference->hasCalibration || reference->revision != 1 || reference->requestId != 2 ||
      !saved || saved->points.zeroCode != 0 || saved->points.referenceCode != 120000 ||
      saved->points.referenceGrams != 1000 || rig.store.writes != 1 ||
      rig.weighing.update(SampleStatus::Ready, {60000, 5500}).grams != 500) {
    return false;
  }
  const auto frame = encodeCalibrationResult(*reference);
  Weighing rebootedWeighing;
  CalibrationController rebooted(rig.store, rebootedWeighing);
  rebooted.restore();
  return frame == std::array<uint8_t, kResultSize>{{1, 2, 2, 2, 2, 0, 1, 0}} &&
         rebooted.snapshot().hasCalibration && !rebooted.snapshot().zeroCaptured &&
         rebooted.snapshot().revision == 1 &&
         rebootedWeighing.update(SampleStatus::Ready, {60000, 100}).grams == 500;
}

constexpr bool rejectsStaleAndDuplicateSamplesAcrossWrap() {
  Rig rig;
  constexpr uint32_t start = 0xffffff00U;
  if (!reports(rig.controller.handleCommand(kZero, start), CalibrationStatus::Sampling)) {
    return false;
  }
  for (unsigned i = 0; i < 25; ++i) {
    if (rig.controller.update(SampleStatus::Ready, {10000, start - 1}, start + 550) ||
        rig.controller.update(SampleStatus::Ready, {10000, start + 499}, start + 550) ||
        rig.controller.update(SampleStatus::Ready, {10000, start + 551}, start + 550)) {
      return false;
    }
  }
  for (unsigned i = 0; i < 19; ++i) {
    const uint32_t at = start + 600 + i * 100;
    if (rig.sample(-10, at) || rig.sample(90000, at)) {
      return false;
    }
  }
  const auto zero = rig.sample(-10, start + 2500);
  const auto reference = capture(rig, kReference, 3000, -120010);
  const auto saved = rig.store.load();
  return reports(zero, CalibrationStatus::Succeeded) && reports(reference, CalibrationStatus::Succeeded) &&
         saved && saved->points.zeroCode == -10 &&
         rig.weighing.update(SampleStatus::Ready, {-60010, 5500}).grams == 500;
}

constexpr bool resetsUnstableWindowAndTimesOut() {
  Rig rig;
  rig.controller.handleCommand(kZero, 0);
  for (uint32_t at = 500; at < 10000; at += 100) {
    if (rig.sample(at % 200 ? 0 : 513, at)) {
      return false;
    }
  }
  const auto timeout = rig.controller.update(SampleStatus::Waiting, {}, 10000);
  return reports(timeout, CalibrationStatus::Unstable) && !timeout->zeroCaptured && rig.store.writes == 0 &&
         reports(capture(rig, kZero, 10100, 100, 256), CalibrationStatus::Succeeded);
}

constexpr bool keepsZeroForSmallSpanAndReadFault() {
  Rig rig;
  capture(rig, kZero, 0, 101);
  const auto smallSpan = capture(rig, kReference, 3000, 4196);
  if (!reports(smallSpan, CalibrationStatus::SpanTooSmall) || !smallSpan->zeroCaptured ||
      rig.store.writes != 0) {
    return false;
  }
  rig.controller.handleCommand(kReference, 6000);
  const auto fault = rig.controller.update(SampleStatus::MissedReady, {}, 6700);
  return reports(fault, CalibrationStatus::Unavailable) && fault->zeroCaptured &&
         reports(capture(rig, kReference, 7000, 4197), CalibrationStatus::Succeeded);
}

constexpr bool reportsUnavailableForMissingOrSaturatedData() {
  Rig rig;
  rig.controller.handleCommand(kZero, 100);
  if (!reports(rig.controller.update(SampleStatus::Waiting, {}, 10100), CalibrationStatus::Unavailable)) {
    return false;
  }
  rig.controller.handleCommand(kZero, 11000);
  return reports(rig.sample(-8388608, 11600), CalibrationStatus::Unavailable) &&
         !rig.controller.snapshot().zeroCaptured && rig.store.writes == 0;
}

constexpr bool busyAndDuplicateDoNotReplacePendingRequest() {
  Rig rig;
  rig.controller.handleCommand(kZero, 0);
  if (!reports(rig.controller.handleCommand(kReference, 100), CalibrationStatus::Busy) ||
      rig.controller.handleCommand({CalibrationOperation::CaptureZero, 0, 0}, 200)) {
    return false;
  }
  for (uint32_t at = 500; at < 2400; at += 100) {
    if (rig.sample(0, at)) {
      return false;
    }
  }
  const auto repeated = rig.controller.handleCommand(kZero, 2399);
  const auto final = rig.sample(0, 2400);
  return reports(repeated, CalibrationStatus::Sampling) &&
         reports(final, CalibrationStatus::Succeeded) && final->requestId == kZero.requestId;
}

constexpr bool cancelAndDisconnectDiscardPendingReference() {
  Rig rig;
  rig.store.bytes = encodeCalibrationRecord({{0, 100000, 1000}, 19});
  rig.controller.restore();
  capture(rig, kZero, 0, 1000);
  rig.controller.handleCommand(kReference, 3000);
  const auto canceled = rig.controller.handleCommand(kCancel, 3600);
  if (!reports(canceled, CalibrationStatus::Canceled) || canceled->zeroCaptured ||
      canceled->revision != 19 || rig.sample(130000, 5400)) {
    return false;
  }
  capture(rig, kZero, 6000, 1000);
  rig.controller.handleCommand(kReference, 9000);
  rig.controller.disconnect();
  return !rig.sample(130000, 11400) && !rig.controller.snapshot().zeroCaptured &&
         rig.controller.snapshot().hasCalibration && rig.controller.snapshot().revision == 19 &&
         reports(rig.controller.handleCommand(kReference, 11500), CalibrationStatus::ZeroRequired) &&
         rig.store.writes == 0;
}

constexpr bool failedSaveKeepsPreviousCalibrationAndCanRetry() {
  Rig rig;
  rig.store.bytes = encodeCalibrationRecord({{0, 100000, 1000}, 65535});
  rig.controller.restore();
  capture(rig, kZero, 0, 10000);
  rig.store.failWrites = true;
  const auto failed = capture(rig, kReference, 3000, 110000);
  if (!reports(failed, CalibrationStatus::StorageError) || !failed->zeroCaptured ||
      failed->revision != 65535 || rig.store.load()->points.zeroCode != 0 ||
      rig.weighing.update(SampleStatus::Ready, {50000, 5500}).grams != 500) {
    return false;
  }
  rig.store.failWrites = false;
  const auto success = capture(rig, kReference, 6000, 110000);
  return reports(success, CalibrationStatus::Succeeded) && success->revision == 0 &&
         success->hasCalibration && !success->zeroCaptured && rig.store.writes == 2 &&
         rig.weighing.update(SampleStatus::Waiting, {}).status == WeightStatus::Unavailable &&
         rig.weighing.update(SampleStatus::Ready, {50000, 8500}).grams == 400;
}

constexpr bool rejectsUnknownOrInvalidSavedRecords() {
  Rig rig;
  auto unknownVersion = encodeCalibrationRecord({{0, 100000, 1000}, 1});
  unknownVersion[0] = 2;
  rig.store.bytes = unknownVersion;
  rig.controller.restore();
  return !rig.controller.snapshot().hasCalibration &&
         !decodeCalibrationRecord(encodeCalibrationRecord({{0, 100000, 0}, 1})) &&
         !decodeCalibrationRecord(encodeCalibrationRecord({{0, 4095, 1000}, 1})) &&
         !decodeCalibrationRecord(encodeCalibrationRecord({{0, 8388607, 1000}, 1}));
}

constexpr bool lostLinkAtCommitKeepsStoredCalibration() {
  Rig rig;
  rig.store.bytes = encodeCalibrationRecord({{0, 100000, 1000}, 11});
  rig.controller.restore();
  capture(rig, kZero, 0, 50);
  rig.controller.handleCommand(kReference, 3000);
  for (uint32_t at = 3500; at < 5400; at += 100) {
    rig.sample(120050, at);
  }
  const auto final = rig.controller.update(SampleStatus::Ready, {120050, 5400}, 5400,
                                           [] { return false; });
  return !final && rig.store.writes == 0 && rig.controller.snapshot().revision == 11 &&
         !rig.controller.snapshot().zeroCaptured;
}

static_assert(completeCalibrationAndRestore(), "calibrate, commit, return matching BLE result and load at reboot");
static_assert(rejectsStaleAndDuplicateSamplesAcrossWrap(), "distinct fresh samples and reversed slope across wrap");
static_assert(resetsUnstableWindowAndTimesOut(), "stability limit and timeout");
static_assert(keepsZeroForSmallSpanAndReadFault(), "second step retries keep zero and honor minimum span");
static_assert(reportsUnavailableForMissingOrSaturatedData(), "missing or saturated ADC input");
static_assert(busyAndDuplicateDoNotReplacePendingRequest(), "busy or duplicate requests preserve pending capture");
static_assert(cancelAndDisconnectDiscardPendingReference(), "cancel or disconnect preserves committed data");
static_assert(failedSaveKeepsPreviousCalibrationAndCanRetry(), "failed save, retry, revision wrap and new sample");
static_assert(rejectsUnknownOrInvalidSavedRecords(), "invalid persisted calibration is ignored");
static_assert(lostLinkAtCommitKeepsStoredCalibration(), "connection lost before commit leaves stored points intact");
constexpr bool multiPointAddAndRecordRoundTrip() {
  Rig rig;
  capture(rig, kZero, 0, 0);
  capture(rig, kReference, 3000, 100000);  // 1000 g @ 100000
  const CalibrationCommand add3kg{CalibrationOperation::AddCalibrationPoint, 4, 3000};
  const auto added = capture(rig, add3kg, 6000, 320000);
  if (!reports(added, CalibrationStatus::Succeeded) || added->revision != 2 ||
      rig.weighing.calibrationPointCount() != 3) {
    return false;
  }
  const auto encodedTable = encodeCalibrationTableRecord(
      {rig.weighing.calibrationTable().baseTwoPoint(), 2, rig.weighing.calibrationTable()});
  const auto decodedTable = decodeCalibrationTableRecord(encodedTable);
  return decodedTable && decodedTable->table.count == 3 &&
         decodedTable->table.points[1].grams == 1000 &&
         decodedTable->table.points[2].grams == 3000 &&
         decodedTable->table.points[2].code == 320000;
}

constexpr bool tareAndRangeModeCommandsSucceed() {
  Rig rig;
  rig.weighing.setCalibration({0, 100000, 1000});
  rig.weighing.update(SampleStatus::Ready, {50000, 100});
  const auto setPrec = rig.controller.handleCommand({CalibrationOperation::SetRangeMode, 10, 1}, 200);
  const auto doTare = rig.controller.handleCommand({CalibrationOperation::Tare, 11, 0}, 300);
  const auto clearTare = rig.controller.handleCommand({CalibrationOperation::Tare, 12, 1}, 400);
  return reports(setPrec, CalibrationStatus::Succeeded) &&
         rig.weighing.rangeMode() == RangeMode::Precision1g &&
         reports(doTare, CalibrationStatus::Succeeded) &&
         reports(clearTare, CalibrationStatus::Succeeded) && !rig.weighing.isTared();
}

static_assert(encodeCalibrationRecord({{-3, -120003, 1000}, 257}) ==
                  CalibrationRecord{{1, 1, 1, 0xe8, 0x03, 0xfd, 0xff, 0xff, 0x3d, 0x2b, 0xfe}},
              "fixed layout for signed ADC codes, grams and revision");
static_assert(multiPointAddAndRecordRoundTrip(), "multi-point calibration add and v2 NVS table serialization");
static_assert(tareAndRangeModeCommandsSucceed(), "BLE tare and range-mode commands");

}  // namespace
