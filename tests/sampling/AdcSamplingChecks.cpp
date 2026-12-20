#include "AdcSampling.h"

#include <array>

namespace {

using scale::Ads1232;
using scale::RawSample;
using scale::SampleStatus;

struct FakePins {
  uint32_t word = 0;
  bool level = true;
  bool forceHighAfterRead = true;
  bool highBeforeFirstClock = false;
  bool clockHigh = false;
  bool reading = false;
  bool configured = false;
  unsigned pulses = 0;
  unsigned readDelays = 0;
  unsigned powerChanges = 0;
  unsigned wakeDelays = 0;
  std::array<bool, 12> powerLevels{};
  std::array<uint32_t, 8> wakeDelayUs{};

  constexpr void configure() { configured = true; }
  constexpr void power(bool high) { powerLevels[powerChanges++] = high; }
  constexpr void clock(bool high) {
    if (reading && high && !clockHigh) {
      ++pulses;
    }
    clockHigh = high;
  }
  constexpr void delayUs(uint32_t us) {
    if (reading) {
      if (us == 1) {
        ++readDelays;
      }
    } else {
      wakeDelayUs[wakeDelays++] = us;
    }
  }
  constexpr bool doutHigh() const {
    if (!reading) {
      return level;
    }
    if (pulses == 0) {
      return highBeforeFirstClock || level;
    }
    if (pulses >= 25) {
      return forceHighAfterRead;
    }
    return ((word >> (24 - pulses)) & 1U) != 0;
  }
  constexpr void beginRead() {
    reading = true;
    pulses = 0;
    readDelays = 0;
  }
  constexpr void endRead() {
    if (pulses >= 25) {
      level = forceHighAfterRead;
    }
    reading = false;
  }
};

struct Rig {
  FakePins pins;
  Ads1232<FakePins> adc{pins};
  RawSample sample{707, 1};

  constexpr void start(uint32_t nowMs = 0) {
    adc.begin(nowMs);
    adc.poll(nowMs + 20, sample);
  }

  constexpr SampleStatus update(uint32_t nowMs, bool doutHigh) {
    pins.level = doutHigh;
    return adc.poll(nowMs, sample);
  }
};

constexpr bool powerUpTiming() {
  Rig rig;
  rig.adc.begin(100);
  if (rig.adc.poll(119, rig.sample) != SampleStatus::Waiting ||
      !rig.pins.configured || rig.pins.powerChanges != 1 ||
      rig.pins.powerLevels[0] || rig.pins.clockHigh) {
    return false;
  }
  rig.adc.poll(120, rig.sample);
  return rig.pins.powerChanges == 4 && rig.pins.powerLevels[1] &&
         !rig.pins.powerLevels[2] && rig.pins.powerLevels[3] &&
         rig.pins.wakeDelays == 2 && rig.pins.wakeDelayUs[0] == 64 &&
         rig.pins.wakeDelayUs[1] == 64 && rig.pins.pulses == 0;
}

constexpr bool transferWord(uint32_t word, int32_t expected) {
  Rig rig;
  rig.start();
  rig.pins.word = word;
  return rig.update(419, true) == SampleStatus::Waiting &&
         rig.update(420, false) == SampleStatus::Ready &&
         rig.sample.code == expected && rig.sample.capturedAtMs == 420 &&
         rig.pins.pulses == 26 && rig.pins.readDelays == 52 &&
         !rig.pins.clockHigh && !rig.pins.reading &&
         rig.adc.poll(421, rig.sample) == SampleStatus::Waiting;
}

constexpr bool firstTimeoutRecovers() {
  Rig rig;
  rig.start();
  if (rig.update(919, true) != SampleStatus::Waiting ||
      rig.update(920, true) != SampleStatus::Timeout ||
      rig.sample.code != 707 || rig.pins.powerLevels[4] ||
      rig.update(939, true) != SampleStatus::Waiting || rig.pins.powerChanges != 5) {
    return false;
  }
  rig.update(940, true);
  rig.update(1339, true);
  rig.pins.word = 123;
  return rig.update(1340, false) == SampleStatus::Ready && rig.sample.code == 123;
}

constexpr bool continuousReadNeedsNoReset() {
  Rig rig;
  rig.start();
  rig.update(419, true);
  rig.pins.word = 12;
  if (rig.update(420, false) != SampleStatus::Ready || rig.sample.code != 12 || rig.pins.pulses != 26) {
    return false;
  }
  rig.update(519, true);
  rig.pins.word = 0xfffffe;
  return rig.update(520, false) == SampleStatus::Ready && rig.sample.code == -2 &&
         rig.sample.capturedAtMs == 520 && rig.pins.powerChanges == 4 && rig.pins.pulses == 25;
}

constexpr bool continuousTimeoutRecovers() {
  Rig rig;
  rig.start();
  rig.update(419, true);
  rig.pins.word = 20;
  if (rig.update(420, false) != SampleStatus::Ready ||
      rig.update(719, true) != SampleStatus::Waiting ||
      rig.update(720, true) != SampleStatus::Timeout || rig.sample.capturedAtMs != 420) {
    return false;
  }
  rig.update(740, true);
  rig.update(1139, true);
  rig.pins.word = 21;
  return rig.update(1140, false) == SampleStatus::Ready && rig.sample.code == 21;
}

constexpr bool startupStuckLowIsNotAZeroSample() {
  Rig rig;
  rig.start();
  return rig.update(419, false) == SampleStatus::Waiting &&
         rig.update(920, false) == SampleStatus::Timeout &&
         rig.pins.pulses == 0 && rig.sample.code == 707;
}

constexpr bool stuckLowAfterClockIsRejected() {
  Rig rig;
  rig.start();
  rig.update(419, true);
  rig.pins.forceHighAfterRead = false;
  if (rig.update(420, false) != SampleStatus::DataLineFault ||
      rig.pins.pulses != 25 || rig.pins.clockHigh || rig.pins.powerLevels[4] ||
      rig.sample.code != 707) {
    return false;
  }
  rig.update(440, true);
  rig.update(839, true);
  rig.pins.forceHighAfterRead = true;
  return rig.update(840, false) == SampleStatus::Ready && rig.sample.code == 0;
}

constexpr bool staleReadyIsNotClocked() {
  Rig rig;
  rig.start();
  rig.update(419, true);
  if (rig.update(440, false) != SampleStatus::MissedReady ||
      rig.pins.pulses != 0 || rig.sample.code != 707) {
    return false;
  }
  rig.update(460, true);
  rig.update(861, true);
  rig.pins.word = 456;
  return rig.update(862, false) == SampleStatus::Ready && rig.sample.code == 456;
}

constexpr bool readinessIsCheckedBeforeClocking() {
  Rig rig;
  rig.start();
  rig.update(419, true);
  rig.pins.highBeforeFirstClock = true;
  return rig.update(420, false) == SampleStatus::DataLineFault &&
         rig.pins.pulses == 0 && !rig.pins.reading && rig.sample.code == 707;
}

constexpr bool powerTimingAcrossMillisWrap() {
  Rig rig;
  rig.adc.begin(0xfffffff0U);
  rig.adc.poll(3, rig.sample);
  if (rig.pins.powerChanges != 1) {
    return false;
  }
  rig.adc.poll(4, rig.sample);
  rig.update(403, true);
  return rig.update(404, false) == SampleStatus::Ready && rig.sample.capturedAtMs == 404;
}

constexpr bool simulationCadenceAndCodes() {
  scale::SimulatedAdc adc;
  RawSample sample{};
  adc.begin(0);
  for (uint32_t i = 1; i <= 61; ++i) {
    const uint32_t at = i * 100;
    const int32_t expected = i > 60 || i <= 20 ? 32 : (i <= 40 ? 120032 : -59968);
    if (adc.poll(at - 1, sample) != SampleStatus::Waiting ||
        adc.poll(at, sample) != SampleStatus::Ready ||
        sample.code != expected || sample.capturedAtMs != at) {
      return false;
    }
  }
  return true;
}

constexpr bool simulationDoesNotCatchUpInBursts() {
  scale::SimulatedAdc adc;
  RawSample sample{};
  constexpr uint32_t start = 0xfffffff0U;
  adc.begin(start);
  return adc.poll(start + 99U, sample) == SampleStatus::Waiting &&
         adc.poll(start + 500U, sample) == SampleStatus::Ready &&
         adc.poll(start + 501U, sample) == SampleStatus::Waiting &&
         adc.poll(start + 600U, sample) == SampleStatus::Ready;
}

static_assert(powerUpTiming(), "PDWN power-up sequence and pulse duration");
static_assert(transferWord(0x000000, 0), "zero conversion and 25 clocks");
static_assert(transferWord(0x012345, 74565), "MSB-first positive conversion");
static_assert(transferWord(0xffffff, -1), "negative conversion");
static_assert(transferWord(0x7fffff, 8388607), "positive full scale");
static_assert(transferWord(0x800000, -8388608), "negative full scale");
static_assert(firstTimeoutRecovers(), "first conversion timeout and recovery");
static_assert(continuousReadNeedsNoReset(), "two consecutive conversions without resetting PDWN");
static_assert(continuousTimeoutRecovers(), "continuous conversion timeout and recovery");
static_assert(startupStuckLowIsNotAZeroSample(), "readiness requires DOUT high before low");
static_assert(stuckLowAfterClockIsRejected(), "DOUT must go high after the 25th clock");
static_assert(staleReadyIsNotClocked(), "an old readiness transition is rejected and sampling recovers");
static_assert(readinessIsCheckedBeforeClocking(), "DRDY is rechecked after entering the critical section");
static_assert(powerTimingAcrossMillisWrap(), "initial timing across millis wrap");
static_assert(simulationCadenceAndCodes(), "simulation emits stable phases at 10 samples per second");
static_assert(simulationDoesNotCatchUpInBursts(), "simulation has no backfill burst across millis wrap");

}  // namespace
