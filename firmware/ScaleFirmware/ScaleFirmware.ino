#include "AdcSampling.h"
#include "CalibrationNvs.h"
#include "ScaleBleService.h"
#include "ScaleProtocol.h"
#include "Weighing.h"

#if defined(SCALE_SIMULATE_ADC)
#include "SimulationCalibrationConsole.h"
scale::SimulatedAdc adc;
scale::SimulationCalibrationConsole console;
constexpr char kSampleSource[] = "simulation";
constexpr char kCalibrationNamespace[] = "scale-sim-cal";
constexpr auto kBleSampleSource = scale::SampleSource::Simulation;
#else
#include "Esp32Ads1232Pins.h"
scale::Esp32Ads1232Pins adcPins;
scale::Ads1232<scale::Esp32Ads1232Pins> adc(adcPins);
constexpr char kSampleSource[] = "ads1232";
constexpr char kCalibrationNamespace[] = "scale-cal";
constexpr auto kBleSampleSource = scale::SampleSource::Adc;
#endif

scale::Weighing weighing;
scale::CalibrationNvs calibrationStore(kCalibrationNamespace);
scale::CalibrationController calibration(calibrationStore, weighing);
scale::ScaleBleService ble;
scale::BleWeightNotifications notifications;
uint32_t bleGeneration = 0;

void printCalibrationResult(const scale::CalibrationResult& result) {
  Serial.printf("# calibration op=%u status=%u request=%u zero=%u saved=%u revision=%u\n",
                static_cast<unsigned>(result.operation), static_cast<unsigned>(result.status),
                static_cast<unsigned>(result.requestId), static_cast<unsigned>(result.zeroCaptured),
                static_cast<unsigned>(result.hasCalibration), static_cast<unsigned>(result.revision));
}

const char* weightStatusName(scale::WeightStatus status) {
  switch (status) {
    case scale::WeightStatus::Valid: return "valid";
    case scale::WeightStatus::NeedsCalibration: return "needs_calibration";
    case scale::WeightStatus::Unavailable: return "unavailable";
    case scale::WeightStatus::OverRange: return "over_range";
  }
  return "unavailable";
}

void setup() {
  Serial.begin(115200);
  Serial.printf("# Scale protocol %u, sample source %s\n",
                static_cast<unsigned>(scale::kProtocolVersion), kSampleSource);
  calibration.restore();
  printCalibrationResult(calibration.snapshot());
  ble.updateSnapshot(calibration.snapshot(), bleGeneration);
  ble.begin(kBleSampleSource == scale::SampleSource::Simulation);
  Serial.println("ms,source,status,raw_code,weight_status,filtered_mg,weight_g");
  adc.begin(millis());
}

void loop() {
  const auto link = ble.link();
  if (link.generation != bleGeneration) {
    bleGeneration = link.generation;
    calibration.disconnect();
    notifications.newConnection();
    Serial.printf("# BLE link generation=%lu connected=%u\n",
                  static_cast<unsigned long>(bleGeneration), static_cast<unsigned>(link.connected));
  }
  const uint32_t nowMs = millis();
  if (!ble.allowsCalibration(link.generation, link.connected)) {
    calibration.disconnect();
  }
  if (const auto command = ble.takeCommand(link.generation)) {
    if (const auto result = calibration.handleCommand(*command, nowMs)) {
      printCalibrationResult(*result);
      ble.queueResult(link.generation, *result);
    }
  }

  scale::RawSample sample{};
  const auto status = adc.poll(nowMs, sample);
  notifications.observeSample(status);
  const auto& weight = weighing.update(status, sample);
  const char* fault = nullptr;
  switch (status) {
    case scale::SampleStatus::Ready:
      Serial.printf("%lu,%s,ready,%ld,%s,", static_cast<unsigned long>(sample.capturedAtMs),
                    kSampleSource, static_cast<long>(sample.code), weightStatusName(weight.status));
      if (weight.status == scale::WeightStatus::Valid || weight.status == scale::WeightStatus::OverRange) {
        Serial.printf("%lld", static_cast<long long>(weight.filteredMilligrams));
      }
      Serial.print(',');
      if (weight.status == scale::WeightStatus::Valid) {
        Serial.print(weight.grams);
      }
      Serial.println();
      break;
    case scale::SampleStatus::Timeout:
      fault = "timeout";
      break;
    case scale::SampleStatus::MissedReady:
      fault = "missed_ready";
      break;
    case scale::SampleStatus::DataLineFault:
      fault = "data_line_fault";
      break;
    case scale::SampleStatus::Waiting:
      break;
  }
  if (fault != nullptr) {
    Serial.printf("%lu,%s,%s,,%s,,\n", static_cast<unsigned long>(nowMs), kSampleSource,
                  fault, weightStatusName(weight.status));
  }
  if (const auto result = calibration.update(status, sample, nowMs, [&] {
        return ble.allowsCalibration(link.generation, link.connected);
      })) {
    printCalibrationResult(*result);
    ble.queueResult(link.generation, *result);
  }
#if defined(SCALE_SIMULATE_ADC)
  if (const auto result = console.poll(calibration, adc, millis(),
                                       ble.allowsCalibration(link.generation, false))) {
    printCalibrationResult(*result);
  }
#endif
  ble.updateSnapshot(calibration.snapshot(), link.generation);
  ble.pollIndications(link, millis());
  if (notifications.due(millis(), link.connected && link.weightSubscribed && !link.failed(), link.congested)) {
    ble.sendWeight(link, notifications.packet(kBleSampleSource, weighing.reading()));
  }
  delay(1);
}
