#pragma once
#include "CircleBikeModel.h"

namespace circle { namespace bike {
enum class BluetoothLight { Off, Ready, Connected };

struct LightFrame {
  static constexpr uint8_t Pixels = 5;
  uint32_t rgb[Pixels]{};
  bool operator==(const LightFrame& other) const { return !memcmp(rgb, other.rgb, sizeof(rgb)); }
};

class LightPreview {
public:
  void update(bool active, uint32_t now) {
    if (active && !active_) started_ = now;
    active_ = active;
  }

  LightFrame frame(uint32_t now) const {
    LightFrame result;
    if (!active_) return result;
    // Elecrow's RGB example holds each primary for a second, then chases white.
    constexpr uint32_t Colors[]{0x190000, 0x001900, 0x000019};
    constexpr uint32_t SolidMs = 3000;
    constexpr uint32_t StepMs = 150;
    constexpr uint32_t ChaseMs = 3 * LightFrame::Pixels * StepMs;
    const uint32_t phase = (now - started_) % (SolidMs + ChaseMs + 500);
    if (phase < SolidMs) {
      for (auto& pixel : result.rgb) pixel = Colors[phase / 1000];
    } else if (phase < SolidMs + ChaseMs) {
      result.rgb[(phase - SolidMs) / StepMs % LightFrame::Pixels] = 0x191919;
    }
    return result;
  }

private:
  bool active_ = false;
  uint32_t started_ = 0;
};

inline LightFrame rideLights(const Ride& ride, Pace pace, BluetoothLight bluetooth, bool linkMissing, bool goal) {
  constexpr uint32_t Amber = 0x2C1B00, Red = 0x2D0500, Green = 0x002C05;
  LightFrame result;
  if (goal && !linkMissing) {
    for (auto& pixel : result.rgb) pixel = Green;
    return result;
  }

  // Reserve the first pixel for Bluetooth. The remaining shapes also distinguish pace without color.
  if (bluetooth == BluetoothLight::Ready) result.rgb[0] = 0x000712;
  else if (bluetooth == BluetoothLight::Connected) result.rgb[0] = 0x00142C;
  if (linkMissing) {
    result.rgb[1] = result.rgb[4] = Amber;
  } else if (ride.running) {
    switch (pace) {
      case Pace::Below: result.rgb[1] = Amber; break;
      case Pace::Above: result.rgb[1] = result.rgb[4] = Red; break;
      case Pace::InRange:
        for (uint8_t i = 1; i < LightFrame::Pixels; ++i) result.rgb[i] = Green;
        break;
      case Pace::Unset: result.rgb[2] = 0x001912; break;
    }
  } else if (ride.started) {
    result.rgb[2] = result.rgb[3] = 0x090909;
  }
  return result;
}

class GoalLight {
public:
  bool tick(const Ride& ride, const Settings& settings, uint32_t now) {
    if (!ride.started) { *this = GoalLight{}; return false; }
    const uint16_t time = settings.values[Settings::TimeGoal];
    const uint16_t distance = settings.values[Settings::DistanceGoal];
    const uint16_t calories = settings.values[Settings::CalorieGoal];
    uint8_t goals = 0;
    if (time && ride.elapsedMs >= uint64_t(time) * 60000) goals |= 1;
    if (distance && ride.km(settings) >= distance / 10.f) goals |= 2;
    if (calories && settings.caloriesAvailable() && ride.kcal(settings) >= calories) goals |= 4;
    if (ride.running && (goals & ~seen_)) {
      lit_ = true;
      since_ = now;
    }
    seen_ = goals;
    if (lit_ && uint32_t(now - since_) >= 1200) lit_ = false;
    return lit_;
  }

private:
  uint8_t seen_ = 0;
  uint32_t since_ = 0;
  bool lit_ = false;
};
}} // namespace circle::bike
