#pragma once
#include "CircleBikeModel.h"

namespace circle { namespace bike {
constexpr uint16_t CscService = 0x1816, CscMeasurement = 0x2A5B, CscFeature = 0x2A5C;
constexpr uint16_t CrankSupported = 0x0002, CadenceAppearance = 0x0483;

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
}} // namespace circle::bike
