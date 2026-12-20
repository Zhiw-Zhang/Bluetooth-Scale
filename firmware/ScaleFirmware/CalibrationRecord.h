#pragma once

#include "Calibration.h"

namespace scale {

// v1: Version, revision, reference mass, signed 24-bit zero and reference codes (11 bytes).
constexpr uint8_t kCalibrationRecordVersion = 1;
using CalibrationRecord = std::array<uint8_t, 11>;

// v2: Version(1), revision(2), count(1), 5 * [grams(2) + signed 24-bit code(3)] = 29 bytes.
constexpr uint8_t kCalibrationTableVersion = 2;
using CalibrationTableRecord = std::array<uint8_t, 4 + kMaxCalibrationPoints * 5>;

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
  return SavedCalibration{points, readU16(&bytes[1]), makeTwoPointTable(points)};
}

constexpr CalibrationTableRecord encodeCalibrationTableRecord(const SavedCalibration& saved) {
  CalibrationTableRecord out{};
  const CalibrationTable table = saved.table.count >= 2 ? saved.table : makeTwoPointTable(saved.points);
  out[0] = kCalibrationTableVersion;
  out[1] = leastSignificantByte(saved.revision);
  out[2] = mostSignificantByte(saved.revision);
  out[3] = table.count;
  for (uint8_t i = 0; i < table.count && i < kMaxCalibrationPoints; ++i) {
    const std::size_t off = 4 + static_cast<std::size_t>(i) * 5;
    out[off] = leastSignificantByte(table.points[i].grams);
    out[off + 1] = mostSignificantByte(table.points[i].grams);
    const auto code = static_cast<uint32_t>(table.points[i].code);
    out[off + 2] = static_cast<uint8_t>(code);
    out[off + 3] = static_cast<uint8_t>(code >> 8);
    out[off + 4] = static_cast<uint8_t>(code >> 16);
  }
  return out;
}

constexpr std::optional<SavedCalibration> decodeCalibrationTableRecord(const CalibrationTableRecord& bytes) {
  if (bytes[0] != kCalibrationTableVersion) {
    return std::nullopt;
  }
  const uint8_t count = bytes[3];
  if (count < 2 || count > kMaxCalibrationPoints) {
    return std::nullopt;
  }
  CalibrationTable table{};
  table.count = count;
  for (uint8_t i = 0; i < count; ++i) {
    const std::size_t off = 4 + static_cast<std::size_t>(i) * 5;
    const uint16_t grams = readU16(&bytes[off]);
    const int32_t code = decodeAds1232(readU16(&bytes[off + 2]) | (static_cast<uint32_t>(bytes[off + 4]) << 16));
    table.points[i] = {code, grams};
  }
  if (!isValidSavedTable(table)) {
    return std::nullopt;
  }
  return SavedCalibration{table.baseTwoPoint(), readU16(&bytes[1]), table};
}

}  // namespace scale
