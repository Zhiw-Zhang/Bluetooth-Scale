#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace scale {

constexpr char kServiceUuid[] = "76bdb85c-afd6-4aa4-bd08-1acf3b121c96";
constexpr char kWeightUuid[] = "76bdb85d-afd6-4aa4-bd08-1acf3b121c96";
constexpr char kCalibrationCommandUuid[] = "76bdb85e-afd6-4aa4-bd08-1acf3b121c96";
constexpr char kCalibrationResultUuid[] = "76bdb85f-afd6-4aa4-bd08-1acf3b121c96";

constexpr uint8_t kProtocolVersion = 1;
constexpr uint8_t kGramUnit = 1;
constexpr uint16_t kMaxGrams = 10000;
constexpr std::size_t kWeightSize = 8;
constexpr std::size_t kCommandSize = 6;
constexpr std::size_t kResultSize = 8;

enum class WeightStatus : uint8_t {
  Valid = 0,
  NeedsCalibration = 1,
  Unavailable = 2,
  OverRange = 3,
};

enum class SampleSource : uint8_t { Adc = 0, Simulation = 1 };

enum class CalibrationOperation : uint8_t {
  None = 0,
  CaptureZero = 1,
  CaptureReference = 2,
  Cancel = 3,
};

enum class CalibrationStatus : uint8_t {
  Idle = 0,
  Sampling = 1,
  Succeeded = 2,
  Unstable = 3,
  Unavailable = 4,
  ZeroRequired = 5,
  SpanTooSmall = 6,
  StorageError = 7,
  Busy = 8,
  Canceled = 9,
};

struct CalibrationCommand {
  CalibrationOperation operation;
  uint16_t requestId;
  uint16_t referenceGrams;
};

struct CalibrationResult {
  CalibrationOperation operation;
  CalibrationStatus status;
  bool zeroCaptured;
  bool hasCalibration;
  uint16_t requestId;
  uint16_t revision;
};

constexpr uint8_t leastSignificantByte(uint16_t value) {
  return static_cast<uint8_t>(value);
}

constexpr uint8_t mostSignificantByte(uint16_t value) {
  return static_cast<uint8_t>(value >> 8);
}

constexpr uint16_t readU16(const uint8_t* bytes) {
  return static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
}

constexpr std::array<uint8_t, kWeightSize> encodeWeight(
    WeightStatus status, SampleSource source, uint16_t sampleSequence, int16_t grams) {
  const uint16_t encodedGrams = status == WeightStatus::Valid ? static_cast<uint16_t>(grams) : 0;
  return {{kProtocolVersion, static_cast<uint8_t>(status), kGramUnit, static_cast<uint8_t>(source),
           leastSignificantByte(sampleSequence), mostSignificantByte(sampleSequence),
           leastSignificantByte(encodedGrams), mostSignificantByte(encodedGrams)}};
}

constexpr bool isValidCalibrationCommand(const CalibrationCommand& command) {
  if (command.requestId == 0) {
    return false;
  }
  switch (command.operation) {
    case CalibrationOperation::CaptureReference:
      return command.referenceGrams >= 1 && command.referenceGrams <= kMaxGrams;
    case CalibrationOperation::CaptureZero:
    case CalibrationOperation::Cancel:
      return command.referenceGrams == 0;
    default:
      return false;
  }
}

constexpr bool decodeCalibrationCommand(
    const uint8_t* bytes, std::size_t size, CalibrationCommand& command) {
  if (size != kCommandSize || bytes[0] != kProtocolVersion) {
    return false;
  }

  const CalibrationCommand candidate{static_cast<CalibrationOperation>(bytes[1]),
                                     readU16(bytes + 2), readU16(bytes + 4)};
  if (!isValidCalibrationCommand(candidate)) {
    return false;
  }
  command = candidate;
  return true;
}

constexpr std::array<uint8_t, kResultSize> encodeCalibrationResult(const CalibrationResult& result) {
  const auto flags = static_cast<uint8_t>((result.zeroCaptured ? 1 : 0) | (result.hasCalibration ? 2 : 0));
  return {{kProtocolVersion, static_cast<uint8_t>(result.operation), static_cast<uint8_t>(result.status),
           flags, leastSignificantByte(result.requestId), mostSignificantByte(result.requestId),
           leastSignificantByte(result.revision), mostSignificantByte(result.revision)}};
}

}  // namespace scale
