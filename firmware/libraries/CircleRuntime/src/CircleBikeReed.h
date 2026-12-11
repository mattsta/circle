#pragma once
#include <Arduino.h>
#include "CircleBikeFeed.h"

namespace circle { namespace bike {
class ReedInput {
public:
  void begin(uint8_t pin) {
    pinMode(pin, INPUT_PULLUP);
    attachInterruptArg(pin, onClose, this, FALLING);
  }

  Reading read(uint32_t& now) {
    portENTER_CRITICAL(&lock_);
    now = millis();
    const Reading sample = counter_.read(now);
    portEXIT_CRITICAL(&lock_);
    return sample;
  }

  void wakeClosure(uint32_t now, uint32_t turnsBeforeSleep) {
    portENTER_CRITICAL(&lock_);
    counter_.wakeClosure(now, turnsBeforeSleep);
    portEXIT_CRITICAL(&lock_);
  }

private:
  static void ARDUINO_ISR_ATTR onClose(void* context) {
    auto& input = *static_cast<ReedInput*>(context);
    portENTER_CRITICAL_ISR(&input.lock_);
    input.counter_.close(millis());
    portEXIT_CRITICAL_ISR(&input.lock_);
  }

  portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  PulseCounter counter_;
};
}} // namespace circle::bike
