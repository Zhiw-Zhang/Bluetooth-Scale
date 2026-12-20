#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "ScaleProtocol.h"

namespace scale {

enum class ButtonEvent : uint8_t { None = 0, ShortPress = 1, LongPress = 2 };

struct BatteryReading {
  uint8_t percent = kBatteryPercentUnknown;
  uint16_t millivolts = 0;
  bool lowBattery = false;
  bool usbPowered = false;
};

constexpr uint8_t estimateLiIonPercent(uint16_t millivolts) {
  if (millivolts == 0) return kBatteryPercentUnknown;
  if (millivolts >= 4160) return 100;
  if (millivolts >= 4020) return static_cast<uint8_t>(85 + ((millivolts - 4020) * 15) / 140);
  if (millivolts >= 3850) return static_cast<uint8_t>(60 + ((millivolts - 3850) * 25) / 170);
  if (millivolts >= 3700) return static_cast<uint8_t>(30 + ((millivolts - 3700) * 30) / 150);
  if (millivolts >= 3450) return static_cast<uint8_t>(10 + ((millivolts - 3450) * 20) / 250);
  if (millivolts >= 3100) return static_cast<uint8_t>(((millivolts - 3100) * 10) / 350);
  return 0;
}

class ScalePeripherals {
 public:
  void begin(bool simulated) {
    simulated_ = simulated;
    pinMode(kTareButtonPin, INPUT_PULLUP);
    pinMode(kLedPin, OUTPUT);
    pinMode(kBuzzerPin, OUTPUT);
    digitalWrite(kLedPin, LOW);
    digitalWrite(kBuzzerPin, LOW);
    if (!simulated_) {
      analogReadResolution(12);
      analogSetPinAttenuation(kBatteryAdcPin, ADC_11db);
    }
    sampleBattery(millis());
  }

  ButtonEvent pollButton(uint32_t nowMs) {
    const bool pressed = (digitalRead(kTareButtonPin) == LOW);
    if (pressed != rawPressed_) {
      rawPressed_ = pressed;
      lastBounceAt_ = nowMs;
    }
    if (nowMs - lastBounceAt_ < kDebounceMs) {
      return ButtonEvent::None;
    }
    if (pressed != stablePressed_) {
      stablePressed_ = pressed;
      if (stablePressed_) {
        pressedAt_ = nowMs;
        longFired_ = false;
      } else if (!longFired_) {
        return ButtonEvent::ShortPress;
      }
    } else if (stablePressed_ && !longFired_ && (nowMs - pressedAt_ >= kLongPressMs)) {
      longFired_ = true;
      return ButtonEvent::LongPress;
    }
    return ButtonEvent::None;
  }

  void beep(uint8_t count, uint16_t durationMs = 60, uint16_t gapMs = 80) {
    if (count == 0) return;
    beepsRemaining_ = count;
    beepDurationMs_ = durationMs;
    beepGapMs_ = gapMs;
    buzzerOn_ = true;
    buzzerStepAt_ = millis();
    digitalWrite(kBuzzerPin, HIGH);
  }

  void updateIndicators(uint32_t nowMs, bool bleConnected,
                        RecipeAlertState recipeState = RecipeAlertState::Inactive) {
    // Non-blocking buzzer pattern
    if (beepsRemaining_ > 0) {
      const uint16_t interval = buzzerOn_ ? beepDurationMs_ : beepGapMs_;
      if (nowMs - buzzerStepAt_ >= interval) {
        buzzerStepAt_ = nowMs;
        if (buzzerOn_) {
          buzzerOn_ = false;
          digitalWrite(kBuzzerPin, LOW);
          --beepsRemaining_;
        } else if (beepsRemaining_ > 0) {
          buzzerOn_ = true;
          digitalWrite(kBuzzerPin, HIGH);
        }
      }
    }

    // Status LED D1 (GPIO32): recipe alert cues take visual priority when active,
    // otherwise low-battery double-blink / BLE solid ON / advertising 1 Hz pulse.
    bool ledHigh = false;
    if (recipeState == RecipeAlertState::OverTarget) {
      ledHigh = (nowMs % 200) < 100;  // 5 Hz urgent strobe
    } else if (recipeState == RecipeAlertState::Reached) {
      const uint32_t phase = nowMs % 1000;
      ledHigh = (phase < 700);  // Bright target-reached hold
    } else if (recipeState == RecipeAlertState::Approaching) {
      ledHigh = (nowMs % 500) < 250;  // 2 Hz approaching pulse
    } else if (battery_.lowBattery) {
      const uint32_t phase = nowMs % 1500;
      ledHigh = (phase < 120) || (phase >= 240 && phase < 360);
    } else if (bleConnected) {
      ledHigh = true;
    } else {
      ledHigh = (nowMs % 1000) < 200;
    }
    digitalWrite(kLedPin, ledHigh ? HIGH : LOW);
  }

  bool pollBattery(uint32_t nowMs) {
    if (nowMs - lastBatterySampleAt_ < kBatteryIntervalMs) {
      return false;
    }
    sampleBattery(nowMs);
    return true;
  }

  const BatteryReading& battery() const { return battery_; }

  void enterDeepSleep() {
    digitalWrite(kLedPin, LOW);
    digitalWrite(kBuzzerPin, LOW);
    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(kTareButtonPin), 0);
    esp_deep_sleep_start();
  }

 private:
  void sampleBattery(uint32_t nowMs) {
    lastBatterySampleAt_ = nowMs;
    if (simulated_) {
      battery_ = {kBatteryPercentUnknown, 0, false, false};
      return;
    }
    uint32_t sumMv = 0;
    for (uint8_t i = 0; i < 16; ++i) {
      sumMv += analogReadMilliVolts(kBatteryAdcPin);
    }
    // V2.1 divider R25 = R26 = 100 kOhm (1:1 -> multiply ADC mV by 2).
    const uint16_t vsysMv = static_cast<uint16_t>((sumMv / 16U) * 2U);
    if (vsysMv < 1500) {
      battery_ = {kBatteryPercentUnknown, 0, false, false};
      return;
    }
    const bool usb = vsysMv >= 4350;
    const bool low = !usb && vsysMv < 3450;
    battery_ = {usb ? static_cast<uint8_t>(100) : estimateLiIonPercent(vsysMv), vsysMv, low, usb};
  }

  static constexpr int kTareButtonPin = 33;  // SW1 (active-low, external 10k pull-up + 100nF)
  static constexpr int kLedPin = 32;         // D1 status LED (active-high via R8=1k)
  static constexpr int kBuzzerPin = 27;      // J4 active buzzer (active-high via Q1 MMBT3904)
  static constexpr int kBatteryAdcPin = 35;  // J3-14 BAT_ADC (ADC1_CH7, 1:1 divider of VSYS_SW)
  static constexpr uint32_t kDebounceMs = 40;
  static constexpr uint32_t kLongPressMs = 1200;
  static constexpr uint32_t kBatteryIntervalMs = 1000;

  bool simulated_ = false;
  bool rawPressed_ = false;
  bool stablePressed_ = false;
  bool longFired_ = false;
  uint32_t lastBounceAt_ = 0;
  uint32_t pressedAt_ = 0;

  uint8_t beepsRemaining_ = 0;
  uint16_t beepDurationMs_ = 60;
  uint16_t beepGapMs_ = 80;
  bool buzzerOn_ = false;
  uint32_t buzzerStepAt_ = 0;

  uint32_t lastBatterySampleAt_ = 0;
  BatteryReading battery_{};
};

}  // namespace scale
