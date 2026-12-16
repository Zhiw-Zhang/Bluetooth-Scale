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
    const auto bytes = encodeCalibrationRecord(calibration);
    const bool saved = preferences.putBytes(kKey, bytes.data(), bytes.size()) == bytes.size();
    preferences.end();
    return saved;
  }

 private:
  static constexpr char kKey[] = "points";
  const char* name_;
};

}  // namespace scale
