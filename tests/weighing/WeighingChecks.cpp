#include "Weighing.h"
#include "RecipeAlert.h"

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
constexpr scale::WeightReading settle(Weighing& weighing, int32_t code, int count = 3) {
  scale::WeightReading out{};
  for (int i = 0; i < count; ++i) {
    out = read(weighing, code);
  }
  return out;
}

constexpr bool multiPointPiecewiseCalibrationCorrectsNonLinearity() {
  scale::CalibrationTable table{};
  table.count = 4;
  table.points[0] = {0, 0};
  table.points[1] = {100000, 1000};   // 100 codes/g in 0..1kg
  table.points[2] = {320000, 3000};   // 110 codes/g in 1..3kg
  table.points[3] = {1160000, 10000}; // 120 codes/g in 3..10kg
  Weighing weighing;
  if (!weighing.setCalibrationTable(table)) return false;
  if (settle(weighing, 50000).grams != 500) return false;
  if (settle(weighing, 210000).grams != 2000) return false;
  return settle(weighing, 740000).grams == 6500;
}

constexpr bool autoMultiIntervalSwitchesAtThreeKgWithHysteresis() {
  Weighing weighing;
  weighing.setCalibration({0, 1000000, 10000});
  weighing.setRangeMode(scale::RangeMode::AutoMultiInterval);
  const auto low = settle(weighing, 200300);      // 2003 g -> 1 g precision step
  const auto midHigh = settle(weighing, 302000);  // 3020 g < 3050 g -> stays 1 g
  const auto high = settle(weighing, 310000);     // 3100 g >= 3050 g -> switches to 5 g
  const auto midLow = settle(weighing, 298000);   // 2980 g > 2950 g -> stays 5 g
  const auto backLow = settle(weighing, 290300);  // 2903 g <= 2950 g -> returns to 1 g
  return low.activeStepGrams == 1 && low.displayGrams == 2003 &&
         midHigh.activeStepGrams == 1 &&
         high.activeStepGrams == 5 && high.displayGrams == 3100 &&
         midLow.activeStepGrams == 5 &&
         backLow.activeStepGrams == 1 && backLow.displayGrams == 2903;
}

constexpr bool tareAndBootAutoZeroWorkInMilligramSpace() {
  Weighing weighing;
  weighing.setCalibration({0, 100000, 1000});
  weighing.setRangeMode(scale::RangeMode::Precision1g);
  // Boot offset of +120 g (within +-1000 g auto-zero range)
  settle(weighing, 12000);
  if (!weighing.tryBootAutoZero() || weighing.isTared()) return false;
  if (settle(weighing, 12000).grams != 0) return false;
  // Place 500 g container (+120 g boot preload = 620 g gross), tare, then add 250 g item (870 g gross)
  settle(weighing, 62000);
  if (!weighing.tare() || !weighing.isTared()) return false;
  if (settle(weighing, 87000).grams != 250) return false;
  // Clearing user tare preserves boot auto-zero: 870 - 120 = 750 g net on empty-zeroed pan
  weighing.clearTare();
  return !weighing.isTared() && settle(weighing, 87000).grams == 750;
}

constexpr bool precisionDeepFilterAndHysteresisSuppressJitter() {
  Weighing weighing;
  weighing.setCalibration({0, 1000000, 10000});  // 100 codes/g
  weighing.setRangeMode(scale::RangeMode::Precision1g);
  settle(weighing, 50000, 8);  // 500.0 g steady
  // Small +-0.8 g jitter around 500.0 g must not flicker displayGrams away from 500 g.
  const auto a = read(weighing, 50080);
  const auto b = read(weighing, 49920);
  const auto c = read(weighing, 50070);
  return a.displayGrams == 500 && b.displayGrams == 500 && c.displayGrams == 500;
}

constexpr bool zeroTrackingCancelsSlowThermalDriftWithoutEatingRealObjects() {
  Weighing weighing;
  weighing.setCalibration({0, 1000000, 10000});  // 100 codes/g -> 30 codes = 0.30 g = 300 mg
  weighing.setRangeMode(scale::RangeMode::Precision1g);
  settle(weighing, 0, 5);
  // Slow thermal drift of +300 mg (within +-450 mg band): after 25 stable samples it tracks to ~0 mg.
  const auto tracked = settle(weighing, 30, 25);
  const bool driftTracked = tracked.filteredMilligrams == 0 && weighing.zeroTrackMilligrams() == 300;
  // Place a real 2 g coin (+2000 mg > 450 mg band): must NEVER be tracked away even after 30 samples.
  const auto coin = settle(weighing, 230, 30);
  const bool coinPreserved = coin.grams == 2 && weighing.zeroTrackMilligrams() == 300;
  return driftTracked && coinPreserved;
}

constexpr bool recipeAlertStateMachineFiresNonRepeatingEdgeCues() {
  scale::RecipeAlertController recipe;
  recipe.setTarget(200);
  if (recipe.state() != scale::RecipeAlertState::Below) return false;
  const auto s1 = recipe.update(WeightStatus::Valid, 150, 1);
  if (s1.state != scale::RecipeAlertState::Below || s1.cue != scale::RecipeCueEvent::None) return false;
  // Enter approaching (180..197 g for 200 g target): fires once, second read stays silent.
  const auto s2 = recipe.update(WeightStatus::Valid, 185, 1);
  const auto s3 = recipe.update(WeightStatus::Valid, 190, 1);
  if (s2.state != scale::RecipeAlertState::Approaching || s2.cue != scale::RecipeCueEvent::Approaching) return false;
  if (s3.state != scale::RecipeAlertState::Approaching || s3.cue != scale::RecipeCueEvent::None) return false;
  // Reach target (198..202 g in 1 g mode): fires once, boundary jitter does not repeat.
  const auto s4 = recipe.update(WeightStatus::Valid, 200, 1);
  const auto s5 = recipe.update(WeightStatus::Valid, 199, 1);
  if (s4.state != scale::RecipeAlertState::Reached || s4.cue != scale::RecipeCueEvent::Reached) return false;
  if (s5.state != scale::RecipeAlertState::Reached || s5.cue != scale::RecipeCueEvent::None) return false;
  // Exceed target (>202 g): fires over-target once.
  const auto s6 = recipe.update(WeightStatus::Valid, 208, 1);
  const auto s7 = recipe.update(WeightStatus::Valid, 212, 1);
  if (s6.state != scale::RecipeAlertState::OverTarget || s6.cue != scale::RecipeCueEvent::OverTarget) return false;
  if (s7.state != scale::RecipeAlertState::OverTarget || s7.cue != scale::RecipeCueEvent::None) return false;
  // Scoop back down below 80% (160 g): re-arms cues for next pour.
  const auto s8 = recipe.update(WeightStatus::Valid, 100, 1);
  const auto s9 = recipe.update(WeightStatus::Valid, 200, 1);
  return s8.state == scale::RecipeAlertState::Below &&
         s9.state == scale::RecipeAlertState::Reached && s9.cue == scale::RecipeCueEvent::Reached;
}

static_assert(simulationProducesExpectedWeights(), "simulated ADC feeds the production weighing path");
static_assert(multiPointPiecewiseCalibrationCorrectsNonLinearity(), "piecewise linear multi-point calibration");
static_assert(autoMultiIntervalSwitchesAtThreeKgWithHysteresis(), "GB/T 7722 multi-interval auto gear switching");
static_assert(tareAndBootAutoZeroWorkInMilligramSpace(), "boot auto-zero and user container tare");
static_assert(precisionDeepFilterAndHysteresisSuppressJitter(), "1 g precision filter and hysteresis suppress steady jitter");
static_assert(zeroTrackingCancelsSlowThermalDriftWithoutEatingRealObjects(), "GB/T 7722 zero-tracking cancels drift without eating real objects");
static_assert(recipeAlertStateMachineFiresNonRepeatingEdgeCues(), "recipe dosing alert state machine fires non-repeating cues");

}  // namespace
