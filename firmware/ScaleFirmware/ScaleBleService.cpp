#include "ScaleBleService.h"

#include <BLEAdvertising.h>

namespace scale {
namespace {

class LinkLock {
 public:
  explicit LinkLock(portMUX_TYPE& mutex) : mutex_(mutex) { portENTER_CRITICAL(&mutex_); }
  ~LinkLock() { portEXIT_CRITICAL(&mutex_); }
  LinkLock(const LinkLock&) = delete;
  LinkLock& operator=(const LinkLock&) = delete;

 private:
  portMUX_TYPE& mutex_;
};

const char* failureName(BleFailure failure) {
  switch (failure) {
    case BleFailure::CommandQueueFull: return "command_queue_full";
    case BleFailure::ResultQueueFull: return "result_queue_full";
    case BleFailure::ConfirmTimeout: return "confirmation_timeout";
    case BleFailure::IndicationError: return "indication_error";
    case BleFailure::None: return "none";
  }
  return "none";
}

}  // namespace

ScaleBleService* ScaleBleService::instance_ = nullptr;

void ScaleBleService::begin(bool simulated) {
  char name[20];
  const auto suffix = static_cast<unsigned>((ESP.getEfuseMac() >> 32) & 0xffff);
  snprintf(name, sizeof(name), simulated ? "Scale-Sim-%04X" : "Scale-%04X", suffix);
  BLEDevice::init(name);
  instance_ = this;
  BLEDevice::setCustomGattsHandler(onGattEvent);

  server_ = BLEDevice::createServer();
  // 5 characteristics + 4 CCCD descriptors need >15 handles (reserve 30 for clean headroom).
  auto* service = server_->createService(BLEUUID(kServiceUuid), 30);
  weight_ = service->createCharacteristic(kWeightUuid, BLECharacteristic::PROPERTY_NOTIFY);
  command_ = service->createCharacteristic(kCalibrationCommandUuid, BLECharacteristic::PROPERTY_WRITE);
  result_ = service->createCharacteristic(kCalibrationResultUuid,
                                           BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_INDICATE);
  telemetryChar_ = service->createCharacteristic(kTelemetryUuid,
                                                  BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  diagnosticsChar_ = service->createCharacteristic(
      kDiagnosticsUuid, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  command_->setAccessPermissions(ESP_GATT_PERM_WRITE);
  result_->setAccessPermissions(ESP_GATT_PERM_READ);
  telemetryChar_->setAccessPermissions(ESP_GATT_PERM_READ);
  diagnosticsChar_->setAccessPermissions(ESP_GATT_PERM_READ);
  result_->setCallbacks(&reader_);
  telemetryChar_->setCallbacks(&telemetryReader_);
  diagnosticsChar_->setCallbacks(&diagnosticsReader_);
  weightSubscription_ = new BLE2902();
  resultSubscription_ = new BLE2902();
  telemetrySubscription_ = new BLE2902();
  diagnosticsSubscription_ = new BLE2902();
  weight_->addDescriptor(weightSubscription_);
  result_->addDescriptor(resultSubscription_);
  telemetryChar_->addDescriptor(telemetrySubscription_);
  diagnosticsChar_->addDescriptor(diagnosticsSubscription_);
  service->start();

  auto* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(kServiceUuid);
  advertising->setScanResponse(true);
  const bool started = advertising->start();
  Serial.printf("# BLE advertising name=%s queued=%u\n", name, static_cast<unsigned>(started));
}

BleLink ScaleBleService::link() {
  const LinkLock lock(mutex_);
  return session_.link();
}

void ScaleBleService::updateSnapshot(const CalibrationResult& snapshot, uint32_t generation) {
  const LinkLock lock(mutex_);
  snapshot_ = snapshot;
  if (!session_.current(generation)) {
    snapshot_.zeroCaptured = false;
  }
}

void ScaleBleService::updateTelemetry(const ScaleTelemetry& telemetry) {
  const LinkLock lock(mutex_);
  telemetry_ = telemetry;
}

void ScaleBleService::updateDiagnostics(const ScaleDiagnostics& diagnostics) {
  const LinkLock lock(mutex_);
  diagnostics_ = diagnostics;
}

CalibrationResult ScaleBleService::readSnapshot(uint16_t connection) {
  const LinkLock lock(mutex_);
  auto snapshot = snapshot_;
  if (!session_.matches(connection)) {
    snapshot.zeroCaptured = false;
  }
  return snapshot;
}

ScaleTelemetry ScaleBleService::readTelemetry() {
  const LinkLock lock(mutex_);
  return telemetry_;
}

ScaleDiagnostics ScaleBleService::readDiagnostics() {
  const LinkLock lock(mutex_);
  return diagnostics_;
}

void ScaleBleService::SnapshotReader::onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t* event) {
  const auto packet = encodeCalibrationResult(instance_->readSnapshot(event->read.conn_id));
  characteristic->setValue(packet.data(), packet.size());
}

void ScaleBleService::TelemetryReader::onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t*) {
  const auto packet = encodeTelemetry(instance_->readTelemetry());
  characteristic->setValue(packet.data(), packet.size());
}

void ScaleBleService::DiagnosticsReader::onRead(BLECharacteristic* characteristic, esp_ble_gatts_cb_param_t*) {
  const auto packet = encodeDiagnostics(instance_->readDiagnostics());
  characteristic->setValue(packet.data(), packet.size());
}

std::optional<CalibrationCommand> ScaleBleService::takeCommand(uint32_t generation) {
  const LinkLock lock(mutex_);
  return session_.takeCommand(generation);
}

bool ScaleBleService::allowsCalibration(uint32_t generation, bool remote) {
  const LinkLock lock(mutex_);
  const auto link = session_.link();
  return session_.current(generation) &&
         (remote ? link.connected && link.resultSubscribed : !link.connected);
}

void ScaleBleService::queueResult(uint32_t generation, const CalibrationResult& result) {
  const LinkLock lock(mutex_);
  session_.queueResult(generation, result);
}

void ScaleBleService::sendWeight(const BleLink& previous, std::array<uint8_t, kWeightSize> packet) {
  esp_gatt_if_t interface;
  {
    const LinkLock lock(mutex_);
    const auto link = session_.link();
    if (!session_.current(previous.generation) || !link.connected || !link.weightSubscribed || link.congested) {
      return;
    }
    interface = interface_;
  }
  if (interface == ESP_GATT_IF_NONE) {
    return;
  }
  const uint32_t at = millis();
  const auto result = esp_ble_gatts_send_indicate(interface, previous.connection, weight_->getHandle(),
                                                  packet.size(), packet.data(), false);
  Serial.printf("# BLE notify ms=%lu seq=%u status=%u queued=%u\n",
                static_cast<unsigned long>(at), static_cast<unsigned>(readU16(packet.data() + 4)),
                static_cast<unsigned>(packet[1]), static_cast<unsigned>(result == ESP_OK));
}

void ScaleBleService::sendTelemetry(const BleLink& previous, const ScaleTelemetry& telemetry) {
  esp_gatt_if_t interface;
  {
    const LinkLock lock(mutex_);
    telemetry_ = telemetry;
    const auto link = session_.link();
    if (!session_.current(previous.generation) || !link.connected || !link.telemetrySubscribed || link.congested) {
      return;
    }
    interface = interface_;
  }
  if (interface == ESP_GATT_IF_NONE) {
    return;
  }
  auto packet = encodeTelemetry(telemetry);
  esp_ble_gatts_send_indicate(interface, previous.connection, telemetryChar_->getHandle(),
                              packet.size(), packet.data(), false);
}

void ScaleBleService::sendDiagnostics(const BleLink& previous, const ScaleDiagnostics& diagnostics) {
  esp_gatt_if_t interface;
  {
    const LinkLock lock(mutex_);
    diagnostics_ = diagnostics;
    const auto link = session_.link();
    if (!session_.current(previous.generation) || !link.connected || !link.diagnosticsSubscribed || link.congested) {
      return;
    }
    interface = interface_;
  }
  if (interface == ESP_GATT_IF_NONE) {
    return;
  }
  auto packet = encodeDiagnostics(diagnostics);
  esp_ble_gatts_send_indicate(interface, previous.connection, diagnosticsChar_->getHandle(),
                              packet.size(), packet.data(), false);
}

void ScaleBleService::pollIndications(const BleLink& previous, uint32_t nowMs) {
  esp_gatt_if_t interface;
  uint16_t failedConnection = 0;
  bool closeLink;
  std::optional<CalibrationResult> result;
  std::optional<GattTrace> trace;
  BleFailure failure;
  {
    const LinkLock lock(mutex_);
    interface = interface_;
    if (interface != ESP_GATT_IF_NONE) {
      result = session_.nextIndication(previous.generation, nowMs);
    }
    closeLink = session_.takeFailedConnection(failedConnection);
    failure = session_.link().failure;
    if (!traces_.empty()) {
      trace = traces_.front();
      traces_.pop();
    }
  }
  if (trace) {
    Serial.printf("# BLE %s ms=%lu conn=%u value=%u\n", trace->event,
                  static_cast<unsigned long>(nowMs), static_cast<unsigned>(trace->connection),
                  static_cast<unsigned>(trace->value));
  }
  if (closeLink) {
    Serial.printf("# BLE closing ms=%lu conn=%u reason=%s\n", static_cast<unsigned long>(nowMs),
                  static_cast<unsigned>(failedConnection), failureName(failure));
    server_->disconnect(failedConnection);
  } else if (result) {
    auto bytes = encodeCalibrationResult(*result);
    if (esp_ble_gatts_send_indicate(interface, previous.connection, result_->getHandle(),
                                    bytes.size(), bytes.data(), true) != ESP_OK) {
      const LinkLock lock(mutex_);
      if (session_.current(previous.generation)) {
        traces_.push({"indication_submit_error", previous.connection, 0});
        session_.confirmIndication(false);
      }
    }
  }
}

void ScaleBleService::onGattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t interface,
                                  esp_ble_gatts_cb_param_t* parameters) {
  if (instance_ && parameters) {
    instance_->handleGattEvent(event, interface, *parameters);
  }
}

void ScaleBleService::handleGattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t interface,
                                       esp_ble_gatts_cb_param_t& parameters) {
  switch (event) {
    case ESP_GATTS_REG_EVT: {
      if (parameters.reg.status == ESP_GATT_OK) {
        const LinkLock lock(mutex_);
        interface_ = interface;
      }
      break;
    }
    case ESP_GATTS_CONNECT_EVT: {
      bool accepted;
      {
        const LinkLock lock(mutex_);
        accepted = session_.connect(parameters.connect.conn_id);
        traces_.push({accepted ? "connected" : "connection_rejected", parameters.connect.conn_id, 0});
        if (accepted) {
          snapshot_.zeroCaptured = false;
        }
      }
      if (!accepted) {
        server_->disconnect(parameters.connect.conn_id);
      } else {
        const uint8_t unsubscribed[2]{};
        weightSubscription_->setValue(unsubscribed, sizeof(unsubscribed));
        resultSubscription_->setValue(unsubscribed, sizeof(unsubscribed));
        telemetrySubscription_->setValue(unsubscribed, sizeof(unsubscribed));
        diagnosticsSubscription_->setValue(unsubscribed, sizeof(unsubscribed));
      }
      break;
    }
    case ESP_GATTS_DISCONNECT_EVT: {
      bool disconnected;
      {
        const LinkLock lock(mutex_);
        disconnected = session_.disconnect(parameters.disconnect.conn_id);
        if (disconnected) {
          snapshot_.zeroCaptured = false;
          traces_.push({"disconnected", parameters.disconnect.conn_id,
                        static_cast<uint16_t>(parameters.disconnect.reason)});
        }
      }
      if (disconnected) {
        BLEDevice::getAdvertising()->start();
      }
      break;
    }
    case ESP_GATTS_WRITE_EVT:
      handleWrite(parameters.write);
      break;
    case ESP_GATTS_CONF_EVT: {
      const LinkLock lock(mutex_);
      if (session_.matches(parameters.conf.conn_id) && parameters.conf.handle == result_->getHandle()) {
        if (parameters.conf.status != ESP_GATT_OK) {
          traces_.push({"indication_confirm_error", parameters.conf.conn_id,
                        static_cast<uint16_t>(parameters.conf.status)});
        }
        session_.confirmIndication(parameters.conf.status == ESP_GATT_OK);
      }
      break;
    }
    case ESP_GATTS_CONGEST_EVT: {
      const LinkLock lock(mutex_);
      if (session_.matches(parameters.congest.conn_id)) {
        if (session_.link().congested != parameters.congest.congested) {
          traces_.push({"congestion", parameters.congest.conn_id,
                        static_cast<uint16_t>(parameters.congest.congested)});
        }
        session_.setCongested(parameters.congest.congested);
      }
      break;
    }
    default:
      break;
  }
}

void ScaleBleService::handleWrite(const esp_ble_gatts_cb_param_t::gatts_write_evt_param& write) {
  if (write.is_prep || write.offset != 0 || write.value == nullptr) {
    return;
  }
  CalibrationCommand command{};
  if (write.handle == command_->getHandle()) {
    if (write.need_rsp && decodeCalibrationCommand(write.value, write.len, command)) {
      const LinkLock lock(mutex_);
      if (session_.matches(write.conn_id)) {
        session_.receive(command);
      }
    }
  } else if (write.len == 2) {
    const auto bits = readU16(write.value);
    const LinkLock lock(mutex_);
    if (session_.matches(write.conn_id)) {
      if (write.handle == weightSubscription_->getHandle()) {
        session_.setWeightSubscription(bits == 1);
      } else if (write.handle == resultSubscription_->getHandle()) {
        session_.setResultSubscription(bits == 2);
      } else if (write.handle == telemetrySubscription_->getHandle()) {
        session_.setTelemetrySubscription(bits == 1);
      } else if (write.handle == diagnosticsSubscription_->getHandle()) {
        session_.setDiagnosticsSubscription(bits == 1);
      }
    }
  }
}

}  // namespace scale
