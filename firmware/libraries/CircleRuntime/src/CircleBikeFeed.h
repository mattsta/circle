#pragma once
#include "CircleWire.h"

namespace circle { namespace bike {
constexpr uint16_t AppId = 268;
constexpr uint32_t MinimumPeriod = 200, MaximumPeriod = 4000;
constexpr uint32_t LinkTimeout = 1500;
constexpr uint8_t ReedChannel = 6;
constexpr uint8_t ReedBroadcast[]{255, 255, 255, 255, 255, 255};

// Cumulative counters survive dropped snapshots. Timing is in the sensor's clock.
struct Reading {
  uint32_t turns = 0, pedalingMs = 0;
  uint16_t ageMs = UINT16_MAX, periodMs = 0;
  static constexpr uint16_t Bytes = 13;

  float rpm(uint32_t elapsed = 0, float periodEstimateMs = 0) const {
    if (!periodMs || elapsed >= MaximumPeriod || ageMs + elapsed >= MaximumPeriod) return 0;
    const float period = periodEstimateMs > 0 ? periodEstimateMs : periodMs;
    const float due = period > periodMs ? period : periodMs;
    const uint32_t age = ageMs + elapsed;
    const float overdue = age > due ? age - due : 0;
    return 60000.f / (period + overdue);
  }

  void encode(uint8_t* data) const {
    data[0] = 1;
    write32(data + 1, turns);
    write32(data + 5, pedalingMs);
    write16(data + 9, ageMs);
    write16(data + 11, periodMs);
  }

  bool decode(const View& view) {
    if (view.header.app != AppId || view.header.kind != Kind::State || view.header.flags ||
        !view.header.session || view.size != Bytes || view.payload[0] != 1) return false;
    const uint16_t period = read16(view.payload + 11);
    if (period && (period < MinimumPeriod || period > MaximumPeriod)) return false;
    turns = read32(view.payload + 1);
    pedalingMs = read32(view.payload + 5);
    ageMs = read16(view.payload + 9);
    periodMs = period;
    return true;
  }
};

class SenderFeed {
public:
  static constexpr size_t FrameBytes = Overhead + Reading::Bytes;
  static constexpr uint32_t Interval = 250;
  static_assert(Interval < LinkTimeout, "The sender must refresh before the receiver times out");
  static_assert(FrameBytes <= 250, "Bike snapshots must fit in portable ESP-NOW");

  void begin(uint32_t session, uint32_t now) {
    session_ = session ? session : 1;
    sequence_ = 0;
    sendNext(now);
  }

  void sendNext(uint32_t now) { sent_ = now - Interval; }

  size_t snapshot(const Reading& reading, uint32_t now, uint8_t (&frame)[FrameBytes]) {
    if (uint32_t(now - sent_) < Interval) return 0;
    sent_ = now;
    uint8_t payload[Reading::Bytes];
    reading.encode(payload);
    const Header header{Kind::State, 0, AppId, 2, session_, sequence_++, now};
    return encode(header, payload, sizeof(payload), frame, sizeof(frame));
  }

private:
  uint32_t session_ = 1, sent_ = 0;
  uint16_t sequence_ = 0;
};

class PulseCounter {
public:
  // Count falling edges only. The caller serializes close() and read().
  void close(uint32_t now) {
    const uint32_t gap = now - last_;
    if (seen_ && gap < MinimumPeriod) return;
    reading_.periodMs = seen_ && gap <= MaximumPeriod ? gap : 0;
    reading_.pedalingMs += reading_.periodMs;
    ++reading_.turns;
    seen_ = true;
    last_ = now;
  }

  Reading read(uint32_t now) const {
    Reading result = reading_;
    const uint32_t age = now - last_;
    result.ageMs = seen_ && age < UINT16_MAX ? age : UINT16_MAX;
    return result;
  }

  void wakeClosure(uint32_t now, uint32_t turnsBeforeSleep) {
    if (reading_.turns == turnsBeforeSleep) close(now);
  }

private:
  Reading reading_;
  uint32_t last_ = 0;
  bool seen_ = false;
};

inline bool newer(uint32_t next, uint32_t last) {
  return next != last && uint32_t(next - last) < (uint32_t(1) << 31);
}

class RemoteFeed {
public:
  bool fresh(uint32_t now) const { return session && uint32_t(now - heard) < LinkTimeout; }

  bool receive(const uint8_t* sender, const View& view, uint32_t now) {
    Reading next;
    if (!next.decode(view) || (session && memcmp(mac, sender, sizeof(mac)))) return false;
    const uint32_t incoming = view.header.session;
    if (incoming == session) {
      if (!newer(view.header.tick, tick) || uint32_t(next.turns - reading.turns) >= (1UL << 31) ||
          uint32_t(next.pedalingMs - reading.pedalingMs) >= (1UL << 31)) return false;
    } else {
      if (incoming == previous_ || fresh(now)) return false;
      previous_ = session;
      session = incoming;
      memcpy(mac, sender, sizeof(mac));
    }
    tick = view.header.tick;
    heard = now;
    reading = next;
    return true;
  }

  Reading reading;
  uint8_t mac[6]{};
  uint32_t session = 0, heard = 0;

private:
  uint32_t tick = 0, previous_ = 0;
};
}} // namespace circle::bike
