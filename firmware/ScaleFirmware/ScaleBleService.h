#pragma once

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>

#include "BleSession.h"

namespace scale {

class ScaleBleService {
 public:
  void begin(bool simulated);
  BleLink link();
  void updateSnapshot(const CalibrationResult& snapshot, uint32_t generation);
  void updateTelemetry(const ScaleTelemetry& telemetry);
  void updateDiagnostics(const ScaleDiagnostics& diagnostics);
  std::optional<CalibrationCommand> takeCommand(uint32_t generation);
  bool allowsCalibration(uint32_t generation, bool remote);
  void queueResult(uint32_t generation, const CalibrationResult& result);
  void sendWeight(const BleLink& link, std::array<uint8_t, kWeightSize> packet);
  void sendTelemetry(const BleLink& link, const ScaleTelemetry& telemetry);
  void sendDiagnostics(const BleLink& link, const ScaleDiagnostics& diagnostics);
  void pollIndications(const BleLink& link, uint32_t nowMs);

 private:
  class SnapshotReader : public BLECharacteristicCallbacks {
   public:
    void onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t* event) override;
  };

  class TelemetryReader : public BLECharacteristicCallbacks {
   public:
    void onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t* event) override;
  };

  class DiagnosticsReader : public BLECharacteristicCallbacks {
   public:
    void onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t* event) override;
  };

  static void onGattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t interface,
                          esp_ble_gatts_cb_param_t* parameters);
  void handleGattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t interface,
                       esp_ble_gatts_cb_param_t& parameters);
  void handleWrite(const esp_ble_gatts_cb_param_t::gatts_write_evt_param& write);
  CalibrationResult readSnapshot(uint16_t connection);
  ScaleTelemetry readTelemetry();
  ScaleDiagnostics readDiagnostics();

  struct GattTrace {
    const char* event;
    uint16_t connection;
    uint16_t value;
  };

  static ScaleBleService* instance_;
  portMUX_TYPE mutex_ = portMUX_INITIALIZER_UNLOCKED;
  BleSession session_;
  BleQueue<GattTrace> traces_;
  CalibrationResult snapshot_{};
  ScaleTelemetry telemetry_{};
  ScaleDiagnostics diagnostics_{};
  esp_gatt_if_t interface_ = ESP_GATT_IF_NONE;
  BLEServer* server_ = nullptr;
  BLECharacteristic* weight_ = nullptr;
  BLECharacteristic* command_ = nullptr;
  BLECharacteristic* result_ = nullptr;
  BLECharacteristic* telemetryChar_ = nullptr;
  BLECharacteristic* diagnosticsChar_ = nullptr;
  BLE2902* weightSubscription_ = nullptr;
  BLE2902* resultSubscription_ = nullptr;
  BLE2902* telemetrySubscription_ = nullptr;
  BLE2902* diagnosticsSubscription_ = nullptr;
  SnapshotReader reader_;
  TelemetryReader telemetryReader_;
  DiagnosticsReader diagnosticsReader_;
};

}  // namespace scale
