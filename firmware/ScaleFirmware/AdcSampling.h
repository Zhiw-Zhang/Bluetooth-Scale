#pragma once

#include <cstdint>

namespace scale {

struct RawSample {
  int32_t code;
  uint32_t capturedAtMs;
};

enum class SampleStatus { Waiting, Ready, Timeout, MissedReady, DataLineFault };

constexpr int32_t decodeAds1232(uint32_t value) {
  return static_cast<int32_t>(value & 0x7fffffU) -
         static_cast<int32_t>(value & 0x800000U);
}

template <typename Pins>
class Ads1232 {
 public:
  explicit constexpr Ads1232(Pins& pins) : pins_(pins) {}

  constexpr void begin(uint32_t nowMs) {
    pins_.configure();
    powerDown(nowMs);
  }

  constexpr void enterPowerDown(uint32_t nowMs) { powerDown(nowMs); }

  constexpr SampleStatus poll(uint32_t nowMs, RawSample& sample) {
    const uint32_t elapsed = nowMs - phaseStartedAtMs_;
    if (phase_ == Phase::PoweredDown) {
      if (elapsed >= kPowerSettleMs) {
        wake(nowMs);
      }
      return SampleStatus::Waiting;
    }

    if (pins_.doutHigh()) {
      lastHighAtMs_ = nowMs;
      observedHigh_ = true;
    } else if (observedHigh_) {
      // Reading soon after the falling edge leaves time before the next update.
      if (nowMs - lastHighAtMs_ > kReadyObservationMs) {
        powerDown(nowMs);
        return SampleStatus::MissedReady;
      }
      const bool selfCalibrate = (phase_ == Phase::Starting);
      uint32_t bits = 0;
      if (!readCode(bits, selfCalibrate)) {
        powerDown(nowMs);
        return SampleStatus::DataLineFault;
      }
      phase_ = Phase::Continuous;
      phaseStartedAtMs_ = nowMs;
      lastHighAtMs_ = nowMs;  // The 25th/26th clock verified the line is high.
      sample = {decodeAds1232(bits), nowMs};
      return SampleStatus::Ready;
    }

    const auto timeoutMs = phase_ == Phase::Starting ? kFirstSampleTimeoutMs : kSampleTimeoutMs;
    if (elapsed >= timeoutMs) {
      powerDown(nowMs);
      return SampleStatus::Timeout;
    }
    return SampleStatus::Waiting;
  }

 private:
  enum class Phase { PoweredDown, Starting, Continuous };

  static constexpr uint32_t kPowerSettleMs = 20;
  static constexpr uint32_t kPowerPulseUs = 64;
  static constexpr uint32_t kFirstSampleTimeoutMs = 900;
  static constexpr uint32_t kSampleTimeoutMs = 300;
  static constexpr uint32_t kReadyObservationMs = 20;
  static constexpr uint32_t kClockHalfPeriodUs = 1;

  constexpr void powerDown(uint32_t nowMs) {
    pins_.clock(false);
    pins_.power(false);
    phase_ = Phase::PoweredDown;
    phaseStartedAtMs_ = nowMs;
    observedHigh_ = false;
  }

  constexpr void wake(uint32_t nowMs) {
    // TI power-up sequence, including the required high and low PDWN pulses.
    pins_.power(true);
    pins_.delayUs(kPowerPulseUs);
    pins_.power(false);
    pins_.delayUs(kPowerPulseUs);
    pins_.power(true);
    phase_ = Phase::Starting;
    phaseStartedAtMs_ = nowMs;
  }

  constexpr bool readCode(uint32_t& bits, bool triggerOffsetCal) {
    pins_.beginRead();
    if (pins_.doutHigh()) {
      pins_.endRead();
      return false;
    }

    for (uint8_t bit = 0; bit < 24; ++bit) {
      pins_.clock(true);
      pins_.delayUs(kClockHalfPeriodUs);
      bits = (bits << 1) | static_cast<uint32_t>(pins_.doutHigh());
      pins_.clock(false);
      pins_.delayUs(kClockHalfPeriodUs);
    }

    // The 25th rising edge restores DRDY/DOUT high for the next conversion.
    pins_.clock(true);
    pins_.delayUs(kClockHalfPeriodUs);
    pins_.clock(false);
    pins_.delayUs(kClockHalfPeriodUs);
    const bool idleHigh = pins_.doutHigh();

    // TI ADS1232 Section 8.4.4: 26th SCLK triggers internal input-shorted self-offset calibration.
    if (idleHigh && triggerOffsetCal) {
      pins_.clock(true);
      pins_.delayUs(kClockHalfPeriodUs);
      pins_.clock(false);
      pins_.delayUs(kClockHalfPeriodUs);
    }

    pins_.endRead();
    return idleHigh;
  }

  Pins& pins_;
  Phase phase_ = Phase::PoweredDown;
  uint32_t phaseStartedAtMs_ = 0;
  uint32_t lastHighAtMs_ = 0;
  bool observedHigh_ = false;
};

class SimulatedAdc {
 public:
  constexpr void begin(uint32_t nowMs) {
    lastSampleAtMs_ = nowMs;
    phase_ = 0;
    samplesInPhase_ = 0;
    holdingCode_ = false;
  }

  constexpr void holdRawCode(int32_t code) {
    heldCode_ = code;
    holdingCode_ = true;
  }

  constexpr SampleStatus poll(uint32_t nowMs, RawSample& sample) {
    constexpr int32_t kCodes[] = {32, 120032, -59968};
    if (nowMs - lastSampleAtMs_ < 100) {
      return SampleStatus::Waiting;
    }

    lastSampleAtMs_ = nowMs;
    sample = {holdingCode_ ? heldCode_ : kCodes[phase_], nowMs};
    if (++samplesInPhase_ == 20) {
      samplesInPhase_ = 0;
      phase_ = (phase_ + 1) % 3;
    }
    return SampleStatus::Ready;
  }

 private:
  uint32_t lastSampleAtMs_ = 0;
  uint8_t phase_ = 0;
  uint8_t samplesInPhase_ = 0;
  int32_t heldCode_ = 0;
  bool holdingCode_ = false;
};

}  // namespace scale
