#include "Weighing.h"

namespace {

using scale::CalibrationPoints;
using scale::SampleStatus;
using scale::Weighing;
using scale::WeightStatus;

constexpr CalibrationPoints kOneGramPerCode{0, 1000, 1000};

constexpr auto read(Weighing& weighing, int32_t code) {
  return weighing.update(SampleStatus::Ready, {code, 0});
}

constexpr auto convert(CalibrationPoints calibration, int32_t code) {
  Weighing weighing;
  weighing.setCalibration(calibration);
  return read(weighing, code);
}

constexpr bool initialStatusAndReadyWithoutCalibration() {
  Weighing weighing;
  return weighing.update(SampleStatus::Waiting, {}).status == WeightStatus::Unavailable &&
         read(weighing, 5).status == WeightStatus::NeedsCalibration &&
         weighing.update(SampleStatus::Timeout, {}).status == WeightStatus::Unavailable &&
         read(weighing, 6).status == WeightStatus::NeedsCalibration;
}

constexpr bool medianSuppressesSpikeAndFollowsStep() {
  Weighing weighing;
  return weighing.setCalibration(kOneGramPerCode) &&
         read(weighing, 500).grams == 500 &&
         read(weighing, 520).grams == 520 &&
         read(weighing, 501).grams == 501 &&
         read(weighing, 600).grams == 520 &&
         read(weighing, 600).grams == 600;
}

constexpr bool waitingLeavesWindowIntact() {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 100);
  read(weighing, 200);
  return weighing.update(SampleStatus::Waiting, {}).grams == 200 &&
         weighing.update(SampleStatus::Waiting, {}).grams == 200 &&
         read(weighing, 300).grams == 200;
}

constexpr bool resetsAfterFault(SampleStatus fault) {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 100);
  read(weighing, 100);
  return weighing.update(fault, {}).status == WeightStatus::Unavailable &&
         weighing.update(SampleStatus::Waiting, {}).status == WeightStatus::Unavailable &&
         read(weighing, 600).grams == 600;
}

constexpr bool saturatedCodeIsRejectedAndWindowReset(int32_t code) {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 100);
  read(weighing, 100);
  return read(weighing, code).status == WeightStatus::Unavailable &&
         read(weighing, 600).grams == 600;
}

constexpr bool rejectsInvalidCalibrationAndKeepsOld() {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  return !weighing.setCalibration({0, 1000, 0}) &&
         !weighing.setCalibration({0, 1000, 10001}) &&
         !weighing.setCalibration({11, 11, 1000}) &&
         !weighing.setCalibration({-8388608, 10, 1000}) &&
         !weighing.setCalibration({0, 8388607, 1000}) &&
         read(weighing, 503).grams == 503;
}

constexpr bool newCalibrationRequiresFreshSample() {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 100);
  read(weighing, 100);
  return weighing.setCalibration({100, 1100, 1000}) &&
         weighing.update(SampleStatus::Waiting, {}).status == WeightStatus::Unavailable &&
         read(weighing, 700).grams == 600;
}

constexpr bool exactOverRangeBeforeRounding(CalibrationPoints calibration, int32_t limitCode, int direction) {
  const auto atLimit = convert(calibration, limitCode);
  const auto outsideLimit = convert(calibration, limitCode + direction);
  const auto insideLimit = convert(calibration, limitCode - direction);
  const int limitGrams = direction * 10000;
  return atLimit.status == WeightStatus::Valid && atLimit.grams == limitGrams &&
         outsideLimit.filteredMilligrams == limitGrams * 1000 &&
         outsideLimit.status == WeightStatus::OverRange && outsideLimit.grams == 0 &&
         insideLimit.status == WeightStatus::Valid && insideLimit.grams == limitGrams;
}

constexpr bool overloadClearsWithNewMeasurements() {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 10001);
  read(weighing, 10001);
  read(weighing, 10001);
  return read(weighing, 500).status == WeightStatus::OverRange &&
         read(weighing, 500).grams == 500;
}

constexpr bool protocolUsesWholeGrams() {
  const auto measured = convert(kOneGramPerCode, 503);
  const auto frame = scale::encodeWeight(measured.status, scale::SampleSource::Simulation, 4660,
                                         measured.grams);
  return frame == std::array<uint8_t, scale::kWeightSize>{{1, 0, 1, 1, 0x34, 0x12, 0xf7, 0x01}};
}

constexpr bool protocolDoesNotEncodeOverRangeWeight() {
  const auto measured = convert(kOneGramPerCode, -20000);
  const auto frame = scale::encodeWeight(measured.status, scale::SampleSource::Adc, 3,
                                         measured.grams);
  return frame == std::array<uint8_t, scale::kWeightSize>{{1, 3, 1, 0, 3, 0, 0, 0}};
}

constexpr bool medianWarmupPublishesTheFirstTwoFreshSamples() {
  Weighing weighing;
  weighing.setCalibration(kOneGramPerCode);
  read(weighing, 100);
  read(weighing, 100);
  read(weighing, 100);
  return weighing.update(SampleStatus::MissedReady, {}).status == WeightStatus::Unavailable &&
         weighing.update(SampleStatus::Waiting, {}).status == WeightStatus::Unavailable &&
         read(weighing, 600).grams == 600 &&
         read(weighing, 900).grams == 900 &&
         read(weighing, 610).grams == 610;
}

constexpr bool simulationProducesExpectedWeights() {
  Weighing weighing;
  weighing.setCalibration(scale::kSimulatedCalibration);
  scale::SimulatedAdc adc;
  scale::RawSample sample{};
  adc.begin(0);
  for (uint32_t i = 1; i <= 42; ++i) {
    const auto sampleStatus = adc.poll(i * 100, sample);
    const auto weight = weighing.update(sampleStatus, sample);
    if (weight.status != WeightStatus::Valid ||
        (i == 20 && weight.grams != 0) ||
        (i == 22 && weight.grams != 1000) ||
        (i == 42 && weight.grams != -500)) {
      return false;
    }
  }
  return true;
}

static_assert(initialStatusAndReadyWithoutCalibration(), "uncalibrated and unavailable states");
static_assert(convert({100, 10100, 1000}, 100).grams == 0, "calibrated empty pan");
static_assert(convert({100, 10100, 1000}, 10100).grams == 1000, "known reference mass");
constexpr auto fractionalWeight = convert({100, 10100, 1000}, 5103);
static_assert(fractionalWeight.filteredMilligrams == 500300 && fractionalWeight.grams == 500,
              "fractional weight retained independently of protocol rounding");
static_assert(convert({100, -1900, 1000}, -901).grams == 501, "reversed sensor polarity");
static_assert(convert({0, 2, 1}, -5).grams == -3, "negative half-gram rounds away from zero");
static_assert(convert({0, 2, 1}, 5).grams == 3, "positive half-gram rounds away from zero");
static_assert(medianSuppressesSpikeAndFollowsStep(), "three-sample median and true load change");
static_assert(waitingLeavesWindowIntact(), "waiting does not insert duplicate samples");
static_assert(resetsAfterFault(SampleStatus::Timeout), "timeout clears stale filter state");
static_assert(resetsAfterFault(SampleStatus::MissedReady), "missed readiness clears stale filter state");
static_assert(resetsAfterFault(SampleStatus::DataLineFault), "data line fault clears stale filter state");
static_assert(saturatedCodeIsRejectedAndWindowReset(-8388608), "negative ADC saturation");
static_assert(saturatedCodeIsRejectedAndWindowReset(8388607), "positive ADC saturation");
static_assert(rejectsInvalidCalibrationAndKeepsOld(), "invalid calibration leaves previous parameters intact");
static_assert(newCalibrationRequiresFreshSample(), "no cached result after replacement calibration");
static_assert(exactOverRangeBeforeRounding({-6000000, 6000000, 10000}, 6000000, 1),
              "positive overload uses the exact result even below milligram separation");
static_assert(exactOverRangeBeforeRounding({6000000, 7200000, 1000}, -6000000, -1),
              "negative overload uses the exact result even below milligram separation");
static_assert(overloadClearsWithNewMeasurements(), "valid in-range result recovers from overload");
static_assert(convert(kOneGramPerCode, -10001).status == WeightStatus::OverRange, "negative range starts below -10 kg");
static_assert(convert(kOneGramPerCode, -32768).status == WeightStatus::OverRange, "wire capacity is not scale range");
static_assert(convert({-8388607, -8388606, 10000}, 8388606).filteredMilligrams ==
                  16777213LL * 10000000,
              "large rational values do not overflow intermediate storage");
static_assert(protocolUsesWholeGrams(), "filtered grams are passed to the existing protocol");
static_assert(protocolDoesNotEncodeOverRangeWeight(), "negative overload sends status without a weight");
static_assert(medianWarmupPublishesTheFirstTwoFreshSamples(), "weight resumes before the median window fills");
static_assert(simulationProducesExpectedWeights(), "simulated ADC feeds the production weighing path");

}  // namespace
