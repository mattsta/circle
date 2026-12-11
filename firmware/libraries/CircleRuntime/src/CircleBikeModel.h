#pragma once
#include "CircleBikeFeed.h"

namespace circle { namespace bike {
enum class Mode : uint16_t { Wired, Remote, Send, Demo };
enum class Page : uint8_t { Time, Speed, Cadence, Distance, Calories, Count };
constexpr int PageCount = int(Page::Count);

inline Page turnPage(Page page, int steps) {
  return Page((int(page) + steps % PageCount + PageCount) % PageCount);
}
enum class EffortLevel : uint16_t { Off, Light, Moderate, Hard, Console };
enum class Pace { Unset, Below, InRange, Above };

struct Settings {
  enum Field : uint8_t { Source, Distance, Mass, Effort, TimeGoal, DistanceGoal, CalorieGoal,
                         Cadence, Width, Fields };
  // Calibrated from the desk bike's counted-turn trials, using a metric distance scale.
  static constexpr uint16_t DefaultDistance = 45; // tenths of a meter per turn
  static constexpr float ConsoleKcalPerTurn = .067f;
  uint16_t values[Fields]{0, DefaultDistance, 0, uint16_t(EffortLevel::Console), 0, 0, 0, 0, 10};

  static uint16_t maximum(Field field) {
    const uint16_t limits[Fields]{uint16_t(Mode::Send), 300, 250, uint16_t(EffortLevel::Console),
                                600, 1500, 3000, 200, 40};
    return limits[field];
  }

  void restore(const Settings& saved, bool legacy) {
    for (uint8_t i = 0; i < Fields; ++i) {
      const auto field = Field(i);
      const uint16_t value = saved.values[field];
      // Version 1 used zero for the unconfigured distance and energy estimates.
      if (legacy && !value && (field == Distance || field == Effort)) continue;
      if (value <= maximum(field)) values[field] = value;
    }
  }

  Mode mode() const { return Mode(values[Source]); }
  float metersPerTurn() const { return values[Distance] / 10.f; }
  float speedKmh(float rpm) const { return rpm * metersPerTurn() * .06f; }
  Pace pace(float rpm) const {
    const int target = values[Cadence], width = values[Width];
    if (!target || rpm <= 0) return Pace::Unset;
    if (rpm < target - width) return Pace::Below;
    return rpm > target + width ? Pace::Above : Pace::InRange;
  }
  EffortLevel effort() const { return EffortLevel(values[Effort]); }
  bool consoleCalories() const { return effort() == EffortLevel::Console; }
  float activeKcalPerMs() const {
    if (consoleCalories()) return 0;
    const float mets[]{1.f, 4.f, 6.8f, 8.f};
    return (mets[values[Effort]] - 1.f) * values[Mass] * .0175f / 60000.f;
  }
  bool caloriesAvailable() const { return consoleCalories() || activeKcalPerMs() > 0; }
};

struct Point { float rpm, km, kcal; bool available; };

class Ride {
public:
  static constexpr uint8_t HistorySize = 45;
  bool running = false, started = false, interrupted = false;
  uint64_t elapsedMs = 0, turns = 0, pedalingMs = 0;

  void sample(uint32_t session, const Reading& reading, uint32_t now) {
    // Smooth each new period once. Repeated reads and radio heartbeats have no new timing.
    if (!reading.periodMs || reading.ageMs >= MaximumPeriod) cadencePeriod_ = 0;
    else if (!cadencePeriod_ || session != session_) cadencePeriod_ = reading.periodMs;
    else if (reading.turns != previous_.turns) cadencePeriod_ = (cadencePeriod_ + reading.periodMs) * .5f;

    if (running && baseline_) {
      if (session != session_) {
        interrupted = true;
        // A new stream starts at zero, but its start time relative to the ride is unknown.
        // Adopt its first snapshot without inventing a count across the restart.
        boundary_ = now;
        trim_ = true;
      } else {
        const uint32_t delta = reading.turns - previous_.turns;
        uint32_t active = reading.pedalingMs - previous_.pedalingMs;
        if (delta && trim_) {
          // Exclude the portion of the first measured interval before Start/Resume.
          const uint32_t sinceBoundary = now - boundary_;
          const uint32_t sincePulse = reading.ageMs;
          if (delta == 1 && active && sinceBoundary < sincePulse + active) {
            active = sinceBoundary > sincePulse ? sinceBoundary - sincePulse : 0;
          }
          trim_ = false;
        }
        turns += delta;
        pedalingMs += active;
      }
    } else if (running) {
      boundary_ = now;
      trim_ = true;
    }
    previous_ = reading;
    session_ = session;
    baseline_ = true;
  }

  void toggle(uint32_t now, bool hasBaseline) {
    advance(now);
    running = !running;
    if (running) {
      started = true;
      baseline_ = baseline_ && hasBaseline;
      boundary_ = now;
      trim_ = true;
    }
  }

  void advance(uint32_t now) {
    if (running) elapsedMs += uint32_t(now - last_);
    last_ = now;
  }

  void skipSleep(uint32_t before, uint32_t after) {
    advance(before);
    last_ = after;
  }

  float cadence(uint32_t elapsed = 0) const { return previous_.rpm(elapsed, cadencePeriod_); }
  float km(const Settings& settings) const { return turns * settings.metersPerTurn() / 1000.f; }
  float kcal(const Settings& settings) const {
    return settings.consoleCalories() ? turns * Settings::ConsoleKcalPerTurn :
                                       pedalingMs * settings.activeKcalPerMs();
  }

  void record(const Settings& settings, bool available, float rpm) {
    if (!running || (count_ && elapsedMs - lastPoint_ < 3000)) return;
    history_[head_] = {rpm, km(settings), kcal(settings), available};
    head_ = (head_ + 1) % HistorySize;
    if (count_ < HistorySize) ++count_;
    lastPoint_ = elapsedMs;
  }

  uint8_t points() const { return count_; }
  const Point& point(uint8_t i) const { return history_[(head_ + HistorySize - count_ + i) % HistorySize]; }

private:
  uint32_t last_ = 0, boundary_ = 0, session_ = 0;
  Reading previous_;
  float cadencePeriod_ = 0;
  bool baseline_ = false, trim_ = false;
  uint64_t lastPoint_ = 0;
  Point history_[HistorySize]{};
  uint8_t head_ = 0, count_ = 0;
};

class DemoRide {
public:
  bool active() const { return active_; }
  void enter(uint32_t now, const Settings& liveSettings) {
    *this = DemoRide{};
    active_ = true;
    started_ = edge_ = now;
    settings = liveSettings;
    if (!settings.values[Settings::Cadence]) {
      settings.values[Settings::Cadence] = 80;
      settings.values[Settings::Width] = 10;
    }
  }
  void leave() { active_ = false; }

  void tick(uint32_t now) {
    const uint32_t intervals[]{1050, 750, 580};
    const uint32_t phase = uint32_t(now - started_) / 12000 % 4;
    if (phase < 3 && uint32_t(now - edge_) >= intervals[phase]) {
      edge_ = now;
      pulses_.close(now);
    }
    reading = pulses_.read(now);
    ride.sample(1, reading, now);
    ride.advance(now);
  }

  Ride ride;
  Reading reading;
  Settings settings;

private:
  PulseCounter pulses_;
  uint32_t started_ = 0, edge_ = 0;
  bool active_ = false;
};
}} // namespace circle::bike
