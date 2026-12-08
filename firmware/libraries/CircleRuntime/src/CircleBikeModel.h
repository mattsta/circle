#pragma once
#include "CircleBikeFeed.h"

namespace circle { namespace bike {
enum class Mode : uint16_t { Wired, Remote, Send, Demo };
enum class Page : uint8_t { Time, Speed, Distance, Calories };

struct Settings {
  enum Field : uint8_t { Source, Distance, Mass, Effort, TimeGoal, DistanceGoal, CalorieGoal,
                         Cadence, Width, Fields };
  uint16_t values[Fields]{0, 0, 0, 0, 0, 0, 0, 0, 10};

  static uint16_t maximum(Field field) {
    const uint16_t limits[Fields]{3, 300, 250, 3, 600, 1500, 3000, 200, 40};
    return limits[field];
  }

  Mode mode() const { return Mode(values[Source]); }
  float metersPerTurn() const {
    return mode() == Mode::Demo && !values[Distance] ? 5.f : values[Distance] / 10.f;
  }
  float activeKcalPerMs() const {
    const float mets[]{1.f, 4.f, 6.8f, 8.f};
    const bool demo = mode() == Mode::Demo;
    const float mass = demo && !values[Mass] ? 70.f : values[Mass];
    const float met = mets[demo && !values[Effort] ? 2 : values[Effort]];
    return (met - 1.f) * mass * .0175f / 60000.f;
  }
};

struct Point { float rpm, km, kcal; bool available; };

class Ride {
public:
  static constexpr uint8_t HistorySize = 45;
  bool running = false, started = false, interrupted = false;
  uint64_t elapsedMs = 0, turns = 0, pedalingMs = 0;

  void sample(uint32_t session, const Reading& reading, uint32_t now) {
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

  float km(const Settings& settings) const { return turns * settings.metersPerTurn() / 1000.f; }
  float kcal(const Settings& settings) const { return pedalingMs * settings.activeKcalPerMs(); }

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
  bool baseline_ = false, trim_ = false;
  uint64_t lastPoint_ = 0;
  Point history_[HistorySize]{};
  uint8_t head_ = 0, count_ = 0;
};
}} // namespace circle::bike
