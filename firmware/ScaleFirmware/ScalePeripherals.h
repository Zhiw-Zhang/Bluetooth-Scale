#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

#include "ScaleProtocol.h"

namespace scale {

enum class ButtonEvent : uint8_t { None = 0, ShortPress = 1, LongPress = 2, PowerOff = 3 };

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
  // Call at the very start of setup() so Q4/Q3 high-side latch engages well within
  // C27's ~800 ms hardware boot-hold window.
  void holdPower() {
    pinMode(kPowerHoldPin, OUTPUT);
    digitalWrite(kPowerHoldPin, HIGH);
  }

  void begin(bool simulated) {
    simulated_ = simulated;
    if (!simulated_) {
      holdPower();
    }
    pinMode(kTareButtonPin, INPUT_PULLUP);
    pinMode(kLedPin, OUTPUT);
    pinMode(kBuzzerPin, OUTPUT);
    digitalWrite(kLedPin, LOW);
    digitalWrite(kBuzzerPin, LOW);
    // If SW1 is still held from waking out of soft-off, ignore until released
    // so releasing the wake press does not fire a spurious Tare event.
    if (digitalRead(kTareButtonPin) == LOW) {
      rawPressed_ = true;
      stablePressed_ = true;
      ignoreUntilRelease_ = true;
    }
    if (!simulated_) {
      analogReadResolution(12);
      analogSetPinAttenuation(kBatteryAdcPin, ADC_11db);
      analogSetPinAttenuation(kUsbAdcPin, ADC_11db);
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
        powerOffFired_ = false;
      } else {
        if (ignoreUntilRelease_) {
          ignoreUntilRelease_ = false;
          return ButtonEvent::None;
        }
        if (!powerOffFired_) {
          const uint32_t heldMs = nowMs - pressedAt_;
          if (heldMs >= kLongPressMs) {
            return ButtonEvent::LongPress;
          }
          return ButtonEvent::ShortPress;
        }
      }
    } else if (stablePressed_ && !ignoreUntilRelease_ && !powerOffFired_ &&
               (nowMs - pressedAt_ >= kPowerOffHoldMs)) {
      powerOffFired_ = true;
      return ButtonEvent::PowerOff;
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

  // V2.2 true hardware power-off: wait for SW1 release (so D6 doesn't re-trigger ON_N),
  // release GPIO13 POWER_HOLD to open Q3 (~1.8 uA standby), and fall back to deep sleep
  // if ESP32 is externally USB-powered on the bench.
  void powerOff() {
    digitalWrite(kLedPin, LOW);
    digitalWrite(kBuzzerPin, HIGH);
    delay(180);
    digitalWrite(kBuzzerPin, LOW);
    while (digitalRead(kTareButtonPin) == LOW) {
      delay(10);
    }
    delay(80);
    digitalWrite(kPowerHoldPin, LOW);
    // Wait up to 3.5 s for R27 (100 kOhm) * C27 (10 uF) to charge ON_N and fully
    // cut off Q3 even at USB 5V + low Vgs(th) worst-case corner.
    delay(3500);
    // Still alive only when externally powered via ESP32's own USB port.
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
    uint32_t sumBatMv = 0;
    uint32_t sumUsbMv = 0;
    for (uint8_t i = 0; i < 16; ++i) {
      sumBatMv += analogReadMilliVolts(kBatteryAdcPin);
      sumUsbMv += analogReadMilliVolts(kUsbAdcPin);
    }
    // V2.2: GPIO35 reads switched true VBAT via Q5 + R25/R26 (1:1);
    //       GPIO39 reads USB_VBUS via R30/R31 (1:1).
    const uint16_t vbatMv = static_cast<uint16_t>((sumBatMv / 16U) * 2U);
    const uint16_t usbMv = static_cast<uint16_t>((sumUsbMv / 16U) * 2U);
    const bool usb = usbPoweredLatch_ ? (usbMv >= 3700) : (usbMv >= 4000);
    usbPoweredLatch_ = usb;

    if (vbatMv < 2500) {
      battery_ = {kBatteryPercentUnknown, 0, false, usb};
      return;
    }
    const bool low = !usb && vbatMv < 3450;
    battery_ = {estimateLiIonPercent(vbatMv), vbatMv, low, usb};
  }

  static constexpr int kPowerHoldPin = 13;   // J3-5 POWER_HOLD -> Q4 gate (HIGH = latch VSYS_SW ON)
  static constexpr int kTareButtonPin = 33;  // SW1 (active-low, diode-ORed via D6 BAV70 to ON_N)
  static constexpr int kLedPin = 32;         // D1 status LED (active-high via R8=1k)
  static constexpr int kBuzzerPin = 27;      // J4 active buzzer (active-high via Q1 MMBT3904)
  static constexpr int kBatteryAdcPin = 35;  // J3-14 BAT_ADC (ADC1_CH7, switched true VBAT / 2)
  static constexpr int kUsbAdcPin = 39;      // J3-16 USB_ADC (ADC1_CH3, USB_VBUS / 2)
  static constexpr uint32_t kDebounceMs = 40;
  static constexpr uint32_t kLongPressMs = 1200;
  static constexpr uint32_t kPowerOffHoldMs = 4000;
  static constexpr uint32_t kBatteryIntervalMs = 1000;

  bool simulated_ = false;
  bool rawPressed_ = false;
  bool stablePressed_ = false;
  bool ignoreUntilRelease_ = false;
  bool powerOffFired_ = false;
  bool usbPoweredLatch_ = false;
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
