#pragma once

#include "Calibration.h"

namespace scale {

// Version, revision, reference mass, signed 24-bit zero and reference codes.
constexpr uint8_t kCalibrationRecordVersion = 1;
using CalibrationRecord = std::array<uint8_t, 11>;

constexpr CalibrationRecord encodeCalibrationRecord(const SavedCalibration& saved) {
  const auto zero = static_cast<uint32_t>(saved.points.zeroCode);
  const auto reference = static_cast<uint32_t>(saved.points.referenceCode);
  return {{
      kCalibrationRecordVersion, leastSignificantByte(saved.revision), mostSignificantByte(saved.revision),
      leastSignificantByte(saved.points.referenceGrams), mostSignificantByte(saved.points.referenceGrams),
      static_cast<uint8_t>(zero), static_cast<uint8_t>(zero >> 8), static_cast<uint8_t>(zero >> 16),
      static_cast<uint8_t>(reference), static_cast<uint8_t>(reference >> 8), static_cast<uint8_t>(reference >> 16),
  }};
}

constexpr std::optional<SavedCalibration> decodeCalibrationRecord(const CalibrationRecord& bytes) {
  if (bytes[0] != kCalibrationRecordVersion) {
    return std::nullopt;
  }
  const auto readCode = [](const uint8_t* raw) {
    return decodeAds1232(readU16(raw) | (static_cast<uint32_t>(raw[2]) << 16));
  };
  const CalibrationPoints points{readCode(&bytes[5]), readCode(&bytes[8]), readU16(&bytes[3])};
  if (!isValidSavedCalibration(points)) {
    return std::nullopt;
  }
  return SavedCalibration{points, readU16(&bytes[1])};
}

}  // namespace scale
