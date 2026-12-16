#pragma once

#include <Arduino.h>
#include <driver/gpio.h>

namespace scale {

class Esp32Ads1232Pins {
 public:
  void configure() {
    gpio_set_direction(kDout, GPIO_MODE_INPUT);
    clock(false);
    power(false);
    gpio_set_direction(kClock, GPIO_MODE_OUTPUT);
    gpio_set_direction(kPower, GPIO_MODE_OUTPUT);
  }

  void clock(bool high) { gpio_set_level(kClock, high); }
  void power(bool high) { gpio_set_level(kPower, high); }
  bool doutHigh() const { return gpio_get_level(kDout) != 0; }
  void delayUs(uint32_t us) { delayMicroseconds(us); }
  void beginRead() { portENTER_CRITICAL(&readLock_); }
  void endRead() { portEXIT_CRITICAL(&readLock_); }

 private:
  static constexpr gpio_num_t kDout = GPIO_NUM_34;
  static constexpr gpio_num_t kClock = GPIO_NUM_25;
  static constexpr gpio_num_t kPower = GPIO_NUM_26;
  portMUX_TYPE readLock_ = portMUX_INITIALIZER_UNLOCKED;
};

}  // namespace scale
