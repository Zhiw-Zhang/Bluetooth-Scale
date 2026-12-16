#include "BleSession.h"

namespace {

using namespace scale;

constexpr CalibrationCommand kZero{CalibrationOperation::CaptureZero, 1, 0};
constexpr CalibrationCommand kCancel{CalibrationOperation::Cancel, 2, 0};
constexpr CalibrationResult kSampling{CalibrationOperation::CaptureZero, CalibrationStatus::Sampling,
                                     false, false, 1, 0};
constexpr CalibrationResult kCaptured{CalibrationOperation::CaptureZero, CalibrationStatus::Succeeded,
                                     true, false, 1, 0};

constexpr bool subscriptionAndConnectionGateCommands() {
  BleSession session;
  session.receive(kZero);
  if (!session.connect(7) || session.connect(9) || session.disconnect(9)) {
    return false;
  }
  const auto generation = session.link().generation;
  session.receive(kZero);
  if (session.takeCommand(generation)) {
    return false;
  }
  session.setResultSubscription(true);
  session.receive(kCancel);
  session.setResultSubscription(false);
  session.setResultSubscription(true);
  session.receive(kZero);
  session.receive(kCancel);
  const auto first = session.takeCommand(generation);
  const auto second = session.takeCommand(generation);
  return first && second && first->requestId == 1 && second->requestId == 2 &&
         !session.takeCommand(generation);
}

constexpr bool reconnectDiscardsOldCommandsAndIndications() {
  BleSession session;
  session.connect(7);
  const auto oldGeneration = session.link().generation;
  session.setResultSubscription(true);
  session.setWeightSubscription(true);
  session.receive(kZero);
  session.queueResult(oldGeneration, kSampling);
  if (!session.nextIndication(oldGeneration, 0) || !session.disconnect(7) || !session.connect(7)) {
    return false;
  }
  const auto fresh = session.link();
  if (fresh.generation == oldGeneration || fresh.resultSubscribed || fresh.weightSubscribed) {
    return false;
  }
  session.setResultSubscription(true);
  session.queueResult(oldGeneration, kCaptured);
  session.confirmIndication(true);
  return !session.takeCommand(oldGeneration) && !session.takeCommand(fresh.generation) &&
         !session.nextIndication(fresh.generation, 100);
}

constexpr bool indicationsAreSerializedAndWaitForSubscription() {
  BleSession session;
  session.connect(0);
  const auto generation = session.link().generation;
  session.queueResult(generation, kCaptured);
  session.setResultSubscription(true);
  if (session.nextIndication(generation, 0)) {
    return false;
  }
  session.queueResult(generation, kSampling);
  session.queueResult(generation, kCaptured);
  session.setCongested(true);
  if (session.nextIndication(generation, 1)) {
    return false;
  }
  session.setCongested(false);
  const auto first = session.nextIndication(generation, 2);
  if (!first || first->status != CalibrationStatus::Sampling || session.nextIndication(generation, 3)) {
    return false;
  }
  session.confirmIndication(true);
  const auto second = session.nextIndication(generation, 4);
  session.confirmIndication(true);
  return second && second->status == CalibrationStatus::Succeeded && !session.nextIndication(generation, 5);
}

constexpr bool missingConfirmationClosesTheLink(uint32_t firstIndicationAt) {
  BleSession session;
  session.connect(9);
  session.setResultSubscription(true);
  const auto generation = session.link().generation;
  session.queueResult(generation, kSampling);
  if (!session.nextIndication(generation, firstIndicationAt)) {
    return false;
  }
  uint16_t id = 0;
  session.nextIndication(generation, firstIndicationAt + 2999);
  if (session.takeFailedConnection(id)) {
    return false;
  }
  session.nextIndication(generation, firstIndicationAt + 3000);
  return !session.current(generation) && session.takeFailedConnection(id) && id == 9 &&
         !session.takeFailedConnection(id);
}

constexpr bool failedConfirmationAndQueueOverflowAreBounded() {
  BleSession session;
  session.connect(9);
  session.setResultSubscription(true);
  const auto firstGeneration = session.link().generation;
  session.queueResult(firstGeneration, kSampling);
  session.nextIndication(firstGeneration, 0);
  session.confirmIndication(false);
  uint16_t id = 0;
  if (!session.takeFailedConnection(id) || id != 9) {
    return false;
  }
  session.disconnect(9);
  session.connect(10);
  session.setResultSubscription(true);
  const auto secondGeneration = session.link().generation;
  for (unsigned i = 0; i < 5; ++i) {
    session.receive(kZero);
  }
  return !session.takeCommand(secondGeneration) && session.takeFailedConnection(id) && id == 10;
}

constexpr bool weightSchedulingDoesNotBackfill() {
  BleWeightNotifications notifications;
  return !notifications.due(0, false, false) && !notifications.due(0, true, true) &&
         notifications.due(0, true, false) && !notifications.due(99, true, false) &&
         notifications.due(100, true, false) && notifications.due(360, true, false) &&
         !notifications.due(360, true, false) && !notifications.due(459, true, false) &&
         notifications.due(460, true, false) && !notifications.due(461, false, false) &&
         notifications.due(462, true, false);
}

constexpr bool sequenceAndClockWrap() {
  BleWeightNotifications notifications;
  for (unsigned i = 0; i < 65536; ++i) {
    notifications.observeSample(SampleStatus::Ready);
  }
  constexpr uint32_t start = 0xfffffffeU;
  const auto packet = notifications.packet(SampleSource::Adc, {WeightStatus::Valid, 2000, 2});
  return readU16(packet.data() + 4) == 0 &&
         notifications.due(start, true, false) && !notifications.due(start + 99U, true, false) &&
         notifications.due(start + 100U, true, false);
}

constexpr bool reconnectWeightWaitsForFirstNewSample() {
  BleWeightNotifications notifications;
  const WeightReading current{WeightStatus::Valid, 503000, 503};
  notifications.observeSample(SampleStatus::Ready);
  const auto available = notifications.packet(SampleSource::Simulation, current);
  notifications.newConnection();
  notifications.observeSample(SampleStatus::Waiting);
  const auto afterReconnect = notifications.packet(SampleSource::Simulation, current);
  notifications.observeSample(SampleStatus::Ready);
  const auto afterSample = notifications.packet(SampleSource::Simulation, current);
  const auto onFault = notifications.packet(SampleSource::Simulation, {});
  return available == std::array<uint8_t, kWeightSize>{{1, 0, 1, 1, 1, 0, 0xf7, 0x01}} &&
         afterReconnect == std::array<uint8_t, kWeightSize>{{1, 2, 1, 1, 1, 0, 0, 0}} &&
         afterSample == std::array<uint8_t, kWeightSize>{{1, 0, 1, 1, 2, 0, 0xf7, 0x01}} &&
         onFault == std::array<uint8_t, kWeightSize>{{1, 2, 1, 1, 2, 0, 0, 0}};
}

static_assert(subscriptionAndConnectionGateCommands(), "commands require the active subscribed connection");
static_assert(reconnectDiscardsOldCommandsAndIndications(), "reused connection IDs cannot reuse queued work");
static_assert(indicationsAreSerializedAndWaitForSubscription(), "one indication in flight and FIFO results");
static_assert(missingConfirmationClosesTheLink(0xffffff00U), "indication timeout and clock rollover");
static_assert(failedConfirmationAndQueueOverflowAreBounded(), "transport errors cause one disconnect");
static_assert(weightSchedulingDoesNotBackfill(), "100 ms weight scheduling with no backfill after stalls");
static_assert(sequenceAndClockWrap(), "sequence rollover and scheduling across millis rollover");
static_assert(reconnectWeightWaitsForFirstNewSample(), "no cached valid frame for the new connection");

}  // namespace
