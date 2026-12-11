#pragma once
#include <stdint.h>

namespace circle { namespace bike {
class IdlePower {
public:
  static constexpr uint32_t ScreenTimeout = 60000;
  static constexpr uint32_t SleepTimeout = 300000;

  void activity(uint32_t now) {
    if (screenOff(now)) {
      woke_ = now;
      wakeCue_ = true;
    }
    lastActivity_ = now;
  }

  bool screenOff(uint32_t now) const { return uint32_t(now - lastActivity_) >= ScreenTimeout; }
  bool sleepDue(uint32_t now) const {
    return uint32_t(now - lastActivity_) >= SleepTimeout && uint32_t(now - lastAttempt_) >= 30000;
  }
  void attemptedSleep(uint32_t now) { lastAttempt_ = now; }

  bool wakeCue(uint32_t now) {
    if (uint32_t(now - woke_) >= 200) wakeCue_ = false;
    return wakeCue_;
  }

private:
  uint32_t lastActivity_ = 0, lastAttempt_ = 0, woke_ = 0;
  bool wakeCue_ = false;
};
}} // namespace circle::bike
