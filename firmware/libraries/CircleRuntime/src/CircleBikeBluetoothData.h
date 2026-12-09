#pragma once
#include <math.h>
#include "CircleBikeModel.h"

namespace circle { namespace bike {
constexpr uint16_t CscService = 0x1816, CscMeasurement = 0x2A5B, CscFeature = 0x2A5C;
constexpr uint16_t CrankSupported = 0x0002, CadenceAppearance = 0x0483;
constexpr uint16_t FtmsService = 0x1826, FtmsFeature = 0x2ACC, FtmsIndoorBikeData = 0x2AD2;
constexpr uint16_t FtmsIndoorBikeType = 0x0020;

inline bool publishesBikeData(Mode input, bool demo, bool ready) {
  return !demo && input != Mode::Send && ready;
}

class CrankStream {
public:
  static constexpr size_t Bytes = 5;

  void changeSource() { haveBaseline_ = haveSourceEvent_ = false; }

  void sample(const Reading& reading, uint32_t clock, uint32_t now) {
    if (!haveBaseline_) {
      sourceTurns_ = reading.turns;
      haveBaseline_ = true;
      return;
    }
    if (reading.turns == sourceTurns_ || reading.ageMs == UINT16_MAX) return;

    const uint32_t sourceEvent = clock - reading.ageMs;
    const uint32_t localEvent = now - reading.ageMs;
    turns_ += uint32_t(reading.turns - sourceTurns_);
    if (haveSourceEvent_) timelineMs_ += uint32_t(sourceEvent - lastSourceEvent_);
    else if (haveEvent_) timelineMs_ += uint32_t(localEvent - lastLocalEvent_);
    else timelineMs_ = localEvent;
    haveEvent_ = haveSourceEvent_ = true;
    sourceTurns_ = reading.turns;
    lastSourceEvent_ = sourceEvent;
    lastLocalEvent_ = localEvent;
  }

  void encode(uint8_t* data) const {
    data[0] = 0x02; // Crank data present.
    write16(data + 1, turns_);
    write16(data + 3, (timelineMs_ % 64000) * 1024 / 1000);
  }

private:
  bool haveBaseline_ = false, haveEvent_ = false, haveSourceEvent_ = false;
  uint32_t sourceTurns_ = 0, lastSourceEvent_ = 0, lastLocalEvent_ = 0;
  uint64_t timelineMs_ = 0;
  uint16_t turns_ = 0;
};

struct IndoorBikeData {
  static constexpr size_t Bytes = 11, FeatureBytes = 8;

  static void features(uint8_t* data) {
    write32(data, (1UL << 1) | (1UL << 2) | (1UL << 12)); // Cadence, distance and elapsed time.
    write32(data + 4, 0); // No target-setting features.
  }

  static bool encode(uint8_t* data, const Ride& ride, const Settings& settings, float rpm) {
    const uint16_t scale = settings.values[Settings::Distance];
    if (!scale) return false;
    if (!ride.running) rpm = 0;
    write16(data, (1U << 2) | (1U << 4) | (1U << 11));
    write16(data + 2, lroundf(fminf(UINT16_MAX, settings.speedKmh(rpm) * 100)));
    write16(data + 4, lroundf(fminf(UINT16_MAX, rpm * 2)));
    constexpr uint32_t MaxDistance = 0xffffff;
    const uint32_t distance = ride.turns > MaxDistance * 10UL / scale ? MaxDistance : ride.turns * scale / 10;
    write16(data + 6, distance);
    data[8] = distance >> 16;
    const uint64_t seconds = ride.elapsedMs / 1000;
    write16(data + 9, seconds > UINT16_MAX ? UINT16_MAX : seconds);
    return true;
  }
};
}} // namespace circle::bike
