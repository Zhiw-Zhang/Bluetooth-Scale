#pragma once

#include <optional>

#include "Weighing.h"

namespace scale {

enum class BleFailure : uint8_t { None, CommandQueueFull, ResultQueueFull, ConfirmTimeout, IndicationError };

struct BleLink {
  uint32_t generation = 0;
  uint16_t connection = 0;
  bool connected = false;
  bool weightSubscribed = false;
  bool resultSubscribed = false;
  bool telemetrySubscribed = false;
  bool diagnosticsSubscribed = false;
  bool congested = false;
  BleFailure failure = BleFailure::None;

  constexpr bool failed() const { return failure != BleFailure::None; }
};

template <typename T>
class BleQueue {
 public:
  constexpr bool push(const T& value) {
    if (size_ == items_.size()) {
      return false;
    }
    items_[(head_ + size_) % items_.size()] = value;
    ++size_;
    return true;
  }

  constexpr bool empty() const { return size_ == 0; }
  constexpr const T& front() const { return items_[head_]; }
  constexpr void pop() {
    head_ = (head_ + 1) % items_.size();
    --size_;
  }

 private:
  std::array<T, 4> items_{};
  size_t head_ = 0;
  size_t size_ = 0;
};

class BleSession {
 public:
  constexpr BleLink link() const { return link_; }

  constexpr bool connect(uint16_t connection) {
    if (link_.connected) {
      return link_.connection == connection;
    }
    resetLink();
    link_.connected = true;
    link_.connection = connection;
    return true;
  }

  constexpr bool disconnect(uint16_t connection) {
    if (!matches(connection)) {
      return false;
    }
    resetLink();
    return true;
  }

  constexpr bool matches(uint16_t connection) const {
    return link_.connected && link_.connection == connection;
  }

  constexpr bool current(uint32_t generation) const {
    return generation == link_.generation && !link_.failed();
  }

  constexpr void setWeightSubscription(bool enabled) { link_.weightSubscribed = enabled; }
  constexpr void setTelemetrySubscription(bool enabled) { link_.telemetrySubscribed = enabled; }
  constexpr void setDiagnosticsSubscription(bool enabled) { link_.diagnosticsSubscribed = enabled; }
  constexpr void setResultSubscription(bool enabled) {
    link_.resultSubscribed = enabled;
    if (!enabled) {
      commands_ = {};
    }
  }
  constexpr void setCongested(bool congested) { link_.congested = congested; }

  constexpr void receive(CalibrationCommand command) {
    if (link_.connected && link_.resultSubscribed && !link_.failed() && !commands_.push(command)) {
      link_.failure = BleFailure::CommandQueueFull;
    }
  }

  constexpr std::optional<CalibrationCommand> takeCommand(uint32_t generation) {
    if (!current(generation) || !link_.connected || !link_.resultSubscribed || commands_.empty()) {
      return std::nullopt;
    }
    const auto command = commands_.front();
    commands_.pop();
    return command;
  }

  constexpr void queueResult(uint32_t generation, const CalibrationResult& result) {
    if (current(generation) && link_.connected && link_.resultSubscribed && !results_.push(result)) {
      link_.failure = BleFailure::ResultQueueFull;
    }
  }

  constexpr std::optional<CalibrationResult> nextIndication(uint32_t generation, uint32_t nowMs) {
    if (!current(generation) || !link_.connected) {
      return std::nullopt;
    }
    if (indicating_) {
      if (nowMs - indicationStartedAt_ >= 3000) {
        link_.failure = BleFailure::ConfirmTimeout;
      }
      return std::nullopt;
    }
    if (!link_.resultSubscribed || link_.congested || results_.empty()) {
      return std::nullopt;
    }
    indicating_ = true;
    indicationStartedAt_ = nowMs;
    return results_.front();
  }

  constexpr void confirmIndication(bool delivered) {
    if (indicating_) {
      indicating_ = false;
      if (delivered) {
        results_.pop();
      } else {
        link_.failure = BleFailure::IndicationError;
      }
    }
  }

  constexpr bool takeFailedConnection(uint16_t& connection) {
    if (!link_.connected || !link_.failed() || closing_) {
      return false;
    }
    closing_ = true;
    connection = link_.connection;
    return true;
  }

 private:
  constexpr void resetLink() {
    const auto generation = link_.generation + 1;
    link_ = {};
    link_.generation = generation;
    commands_ = {};
    results_ = {};
    indicating_ = false;
    closing_ = false;
  }

  BleLink link_{};
  BleQueue<CalibrationCommand> commands_;
  BleQueue<CalibrationResult> results_;
  uint32_t indicationStartedAt_ = 0;
  bool indicating_ = false;
  bool closing_ = false;
};

class BleWeightNotifications {
 public:
  constexpr void newConnection() {
    fresh_ = false;
    scheduled_ = false;
  }

  constexpr void observeSample(SampleStatus status) {
    if (status == SampleStatus::Ready) {
      ++sequence_;
      fresh_ = true;
    }
  }

  constexpr bool due(uint32_t nowMs, bool subscribed, bool congested) {
    if (!subscribed) {
      scheduled_ = false;
      return false;
    }
    if (congested || (scheduled_ && nowMs - lastSentAt_ < 100)) {
      return false;
    }
    lastSentAt_ = nowMs;
    scheduled_ = true;
    return true;
  }

  constexpr auto packet(SampleSource source, const WeightReading& weight) const {
    return encodeWeight(fresh_ ? weight.status : WeightStatus::Unavailable, source, sequence_, weight.grams);
  }

 private:
  uint16_t sequence_ = 0;
  uint32_t lastSentAt_ = 0;
  bool fresh_ = false;
  bool scheduled_ = false;
};

}  // namespace scale
