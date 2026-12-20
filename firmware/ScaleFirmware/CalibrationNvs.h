#pragma once

#include <Preferences.h>

#include "CalibrationRecord.h"

namespace scale {

class CalibrationNvs {
 public:
  explicit CalibrationNvs(const char* name) : name_(name) {}

  std::optional<SavedCalibration> load() const {
    Preferences preferences;
    if (!preferences.begin(name_, true)) {
      return std::nullopt;
    }
    if (preferences.isKey(kTableKey)) {
      CalibrationTableRecord tableBytes{};
      if (preferences.getBytes(kTableKey, tableBytes.data(), tableBytes.size()) == tableBytes.size()) {
        preferences.end();
        if (const auto decoded = decodeCalibrationTableRecord(tableBytes)) {
          return decoded;
        }
        return std::nullopt;
      }
    }
    CalibrationRecord bytes{};
    const bool read = preferences.isKey(kKey) &&
                      preferences.getBytes(kKey, bytes.data(), bytes.size()) == bytes.size();
    preferences.end();
    return read ? decodeCalibrationRecord(bytes) : std::nullopt;
  }

  bool save(const SavedCalibration& calibration) const {
    Preferences preferences;
    if (!preferences.begin(name_)) {
      return false;
    }
    const auto tableBytes = encodeCalibrationTableRecord(calibration);
    const auto legacyBytes = encodeCalibrationRecord(calibration);
    const bool savedTable = preferences.putBytes(kTableKey, tableBytes.data(), tableBytes.size()) == tableBytes.size();
    const bool savedLegacy = preferences.putBytes(kKey, legacyBytes.data(), legacyBytes.size()) == legacyBytes.size();
    preferences.end();
    return savedTable && savedLegacy;
  }

 private:
  static constexpr char kKey[] = "points";
  static constexpr char kTableKey[] = "table";
  const char* name_;
};

}  // namespace scale
