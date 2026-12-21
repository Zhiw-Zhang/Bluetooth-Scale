#include "AdcSampling.h"
#include "CalibrationNvs.h"
#include "RecipeAlert.h"
#include "ScaleBleService.h"
#include "ScalePeripherals.h"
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
scale::ScalePeripherals peripherals;
scale::RecipeAlertController recipeAlert;
uint32_t bleGeneration = 0;
uint32_t lastActivityAtMs = 0;
uint32_t lastDiagnosticsSentAtMs = 0;
int16_t lastActiveGrams = 0;
bool prevOverRange = false;
bool telemetryDirty = false;
bool diagnosticsDirty = false;
constexpr uint32_t kIdleSleepTimeoutMs = 300000;  // 5 minutes idle auto-sleep
constexpr uint32_t kDiagnosticsIntervalMs = 500;  // 2 Hz live raw ADC & zero-track diagnostics

scale::ScaleTelemetry buildTelemetry() {
  const auto& batt = peripherals.battery();
  const auto& reading = weighing.reading();
  return {
      batt.percent,
      batt.millivolts,
      weighing.rangeMode(),
      reading.activeStepGrams,
      weighing.isTared(),
      batt.lowBattery,
      batt.usbPowered,
      reading.stable,
      weighing.calibrationPointCount(),
  };
}

scale::ScaleDiagnostics buildDiagnostics() {
  return {
      weighing.zeroTrackingEnabled(),
      weighing.lastRawValid(),
      weighing.noisePeakToPeakCodes(),
      weighing.lastRawCode(),
      weighing.zeroTrackMilligrams(),
      recipeAlert.state(),
  };
}

void printCalibrationResult(const scale::CalibrationResult& result) {
  Serial.printf("# calibration op=%u status=%u request=%u zero=%u saved=%u revision=%u pts=%u\n",
                static_cast<unsigned>(result.operation), static_cast<unsigned>(result.status),
                static_cast<unsigned>(result.requestId), static_cast<unsigned>(result.zeroCaptured),
                static_cast<unsigned>(result.hasCalibration), static_cast<unsigned>(result.revision),
                static_cast<unsigned>(weighing.calibrationPointCount()));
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
#if !defined(SCALE_SIMULATE_ADC)
  peripherals.holdPower();  // Engage V2.2 Q3/Q4 power latch immediately on boot
#endif
  Serial.begin(115200);
  Serial.printf("# Scale V2.2 protocol %u, sample source %s\n",
                static_cast<unsigned>(scale::kProtocolVersion), kSampleSource);
  peripherals.begin(kBleSampleSource == scale::SampleSource::Simulation);
  weighing.setRangeMode(scale::RangeMode::AutoMultiInterval);
  calibration.restore();
  printCalibrationResult(calibration.snapshot());
  ble.updateSnapshot(calibration.snapshot(), bleGeneration);
  ble.updateTelemetry(buildTelemetry());
  ble.updateDiagnostics(buildDiagnostics());
  ble.begin(kBleSampleSource == scale::SampleSource::Simulation);
  Serial.println("ms,source,status,raw_code,weight_status,filtered_mg,weight_g");
  lastActivityAtMs = millis();
  adc.begin(lastActivityAtMs);
  peripherals.beep(1, 50);
}

void loop() {
  const uint32_t nowMs = millis();
  const auto link = ble.link();
  if (link.generation != bleGeneration) {
    bleGeneration = link.generation;
    calibration.disconnect();
    recipeAlert.reset();
    notifications.newConnection();
    telemetryDirty = true;
    diagnosticsDirty = true;
    lastActivityAtMs = nowMs;
    Serial.printf("# BLE link generation=%lu connected=%u\n",
                  static_cast<unsigned long>(bleGeneration), static_cast<unsigned>(link.connected));
  }
  if (link.connected) {
    lastActivityAtMs = nowMs;
  }
  if (!ble.allowsCalibration(link.generation, link.connected)) {
    calibration.disconnect();
  }

  // Hardware SW1 (GPIO33): short press = Tare, 1.2–4 s = Cycle Range Mode, >= 4 s = Power Off
  const auto btn = peripherals.pollButton(nowMs);
  if (btn == scale::ButtonEvent::ShortPress) {
    lastActivityAtMs = nowMs;
    if (weighing.tare()) {
      peripherals.beep(1, 60);
      telemetryDirty = true;
      Serial.println("# SW1 short press -> tare");
    }
  } else if (btn == scale::ButtonEvent::LongPress) {
    lastActivityAtMs = nowMs;
    const auto nextMode = static_cast<scale::RangeMode>(
        (static_cast<uint8_t>(weighing.rangeMode()) + 1U) % 3U);
    weighing.setRangeMode(nextMode);
    peripherals.beep(2, 50, 70);
    telemetryDirty = true;
    Serial.printf("# SW1 long press -> rangeMode=%u\n", static_cast<unsigned>(nextMode));
  } else if (btn == scale::ButtonEvent::PowerOff) {
#if !defined(SCALE_SIMULATE_ADC)
    Serial.println("# SW1 4s hold -> hardware power off (wake via SW1)");
    Serial.flush();
    adc.enterPowerDown(nowMs);
    peripherals.powerOff();
#endif
  }

  if (const auto command = ble.takeCommand(link.generation)) {
    lastActivityAtMs = nowMs;
    if (const auto result = calibration.handleCommand(*command, nowMs)) {
      printCalibrationResult(*result);
      ble.queueResult(link.generation, *result);
      if (result->status == scale::CalibrationStatus::Succeeded) {
        if (result->operation == scale::CalibrationOperation::Tare ||
            result->operation == scale::CalibrationOperation::SetRangeMode) {
          peripherals.beep(1, 50);
          telemetryDirty = true;
        } else if (result->operation == scale::CalibrationOperation::SetRecipeTarget) {
          recipeAlert.setTarget(command->referenceGrams);
          peripherals.beep(1, 40);
          diagnosticsDirty = true;
          Serial.printf("# recipe target=%u g\n", static_cast<unsigned>(command->referenceGrams));
        }
      }
    }
  }

  scale::RawSample sample{};
  const auto status = adc.poll(nowMs, sample);
  notifications.observeSample(status);
  const auto& weight = weighing.update(status, sample);

  // Power-on auto-zero (+-10% F.S) once first stable reading arrives on real hardware.
#if !defined(SCALE_SIMULATE_ADC)
  if (weighing.tryBootAutoZero()) {
    Serial.println("# boot auto-zero applied");
    telemetryDirty = true;
  }
#endif

  if (status == scale::SampleStatus::Ready && weight.status == scale::WeightStatus::Valid) {
    const int delta = weight.grams - lastActiveGrams;
    if (delta >= 5 || delta <= -5) {
      lastActiveGrams = weight.grams;
      lastActivityAtMs = nowMs;
    }
  }
  const bool overRangeNow = (weight.status == scale::WeightStatus::OverRange);
  if (overRangeNow && !prevOverRange) {
    peripherals.beep(3, 60, 70);
  }
  prevOverRange = overRangeNow;

  // Update recipe dosing state machine and trigger non-repeating audio/LED alerts.
  const auto recipeUpdate = recipeAlert.update(weight.status, weight.grams, weight.activeStepGrams);
  if (recipeUpdate.stateChanged) {
    diagnosticsDirty = true;
    Serial.printf("# recipe state=%u weight=%d target=%u\n",
                  static_cast<unsigned>(recipeUpdate.state), static_cast<int>(weight.grams),
                  static_cast<unsigned>(recipeAlert.targetGrams()));
  }
  switch (recipeUpdate.cue) {
    case scale::RecipeCueEvent::Approaching:
      peripherals.beep(1, 45);
      break;
    case scale::RecipeCueEvent::Reached:
      peripherals.beep(2, 80, 80);
      break;
    case scale::RecipeCueEvent::OverTarget:
      peripherals.beep(3, 60, 60);
      break;
    case scale::RecipeCueEvent::None:
      break;
  }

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
    if (result->status == scale::CalibrationStatus::Succeeded &&
        (result->operation == scale::CalibrationOperation::CaptureReference ||
         result->operation == scale::CalibrationOperation::AddCalibrationPoint)) {
      peripherals.beep(2, 70, 70);
      telemetryDirty = true;
    }
  }
#if defined(SCALE_SIMULATE_ADC)
  if (const auto result = console.poll(calibration, adc, recipeAlert, millis(),
                                       ble.allowsCalibration(link.generation, false))) {
    printCalibrationResult(*result);
    telemetryDirty = true;
    diagnosticsDirty = true;
  }
#endif

  if (peripherals.pollBattery(nowMs) || telemetryDirty) {
    telemetryDirty = false;
    ble.sendTelemetry(link, buildTelemetry());
  }
  if (diagnosticsDirty || (nowMs - lastDiagnosticsSentAtMs >= kDiagnosticsIntervalMs)) {
    diagnosticsDirty = false;
    lastDiagnosticsSentAtMs = nowMs;
    ble.sendDiagnostics(link, buildDiagnostics());
  }
  peripherals.updateIndicators(nowMs, link.connected, recipeAlert.state());

  ble.updateSnapshot(calibration.snapshot(), link.generation);
  ble.pollIndications(link, millis());
  if (notifications.due(millis(), link.connected && link.weightSubscribed && !link.failed(), link.congested)) {
    ble.sendWeight(link, notifications.packet(kBleSampleSource, weighing.reading()));
  }

  // 5-minute idle auto power-off (real hardware only, when BLE is disconnected and not USB powered).
#if !defined(SCALE_SIMULATE_ADC)
  if (!link.connected && !peripherals.battery().usbPowered &&
      (nowMs - lastActivityAtMs >= kIdleSleepTimeoutMs)) {
    Serial.println("# 5-min idle -> hardware power off (wake via SW1)");
    Serial.flush();
    adc.enterPowerDown(nowMs);
    peripherals.powerOff();
  }
#endif

  delay(1);
}
