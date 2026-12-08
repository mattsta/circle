#pragma once
#include <CircleBikeRender.h>
#include <cassert>
#include <cstdio>
#include <string>

namespace {
struct BikeCanvas {
  int x = 0, y = 0, size = 0, lines = 0;
  std::string labels;
  void fillScreen(int) { labels.clear(); lines = 0; }
  void setTextSize(int value) { size = value; }
  void setTextColor(int, int) {}
  void setCursor(int a, int b) { x = a; y = b; }
  void drawLine(int, int, int, int, int) { ++lines; }
  void fillCircle(int, int, int, int) {}
  void print(const char* text) {
    if (!*text) return;
    for (int a : {x, x + int(strlen(text)) * size * 6 - 1}) {
      for (int b : {y, y + size * 8 - 1}) {
        assert((a - 120) * (a - 120) + (b - 120) * (b - 120) < 120 * 120);
      }
    }
    labels += text;
  }
};

void bikeChecks() {
  using namespace circle;
  using namespace circle::bike;
  PulseCounter pulses;
  assert(pulses.read(0).ageMs == UINT16_MAX);
  pulses.close(0xfffffff0);
  pulses.close(2); // bounced closure across millis() wrap
  pulses.close(984);
  Reading sample = pulses.read(1034);
  assert(sample.turns == 2 && sample.pedalingMs == 1000 && sample.ageMs == 50);
  assert(sample.rpm() == 60 && sample.rpm(1950) == 30 && sample.rpm(3950) == 0);
  pulses.close(6984);
  assert(pulses.read(6984).turns == 3 && pulses.read(6984).pedalingMs == 1000);
  assert(pulses.read(6984).periodMs == 0);

  const uint8_t mac[]{1, 2, 3, 4, 5, 6}, other[]{2, 2, 3, 4, 5, 6};
  uint8_t bytes[Reading::Bytes], frame[MaxFrame];
  sample.encode(bytes);
  const Header header{Kind::State, 0, AppId, 2, 17, 65535, 0xfffffff0};
  const size_t size = encode(header, bytes, sizeof(bytes), frame, sizeof(frame));
  assert(size == 37);
  for (size_t i = 0; i < size; ++i) std::printf("%02x", frame[i]);
  std::puts("");

  View packet{};
  assert(decode(frame, size, packet));
  RemoteFeed feed;
  assert(feed.receive(mac, packet, 500));
  assert(!feed.receive(mac, packet, 700));
  packet.header.tick = 984;
  sample.turns = 10; sample.pedalingMs = 9000;
  sample.encode(bytes);
  packet.payload = bytes;
  assert(!feed.receive(other, packet, 800));
  assert(feed.receive(mac, packet, 800)); // skipped frames and wrapped sender tick
  assert(!feed.fresh(2300) && feed.reading.turns == 10);
  packet.header.tick = 700;
  assert(!feed.receive(mac, packet, 2300));
  packet.header.session = 18;
  assert(!feed.receive(mac, packet, 2299));
  assert(feed.receive(mac, packet, 2300));
  packet.header.session = 17;
  assert(!feed.receive(mac, packet, 4000));
  bytes[0] = 2;
  assert(!sample.decode(packet));

  Settings settings;
  assert(settings.metersPerTurn() == 0 && settings.activeKcalPerMs() == 0);
  settings.values[Settings::Distance] = 50;
  settings.values[Settings::Mass] = 70;
  settings.values[Settings::Effort] = 2;
  settings.values[Settings::TimeGoal] = 20;
  settings.values[Settings::DistanceGoal] = 100;
  settings.values[Settings::CalorieGoal] = 50;
  settings.values[Settings::Cadence] = 60;

  Ride ride;
  PulseCounter local;
  local.close(500);
  ride.sample(1, local.read(1000), 1000);
  ride.toggle(1000, true);
  local.close(1500);
  ride.sample(1, local.read(1500), 1500);
  ride.advance(1500);
  ride.record(settings, true, 60);
  assert(ride.turns == 1 && ride.pedalingMs == 500 && ride.elapsedMs == 500);
  ride.toggle(1500, false);
  local.close(2500);
  ride.sample(1, local.read(2500), 2500);
  ride.toggle(2500, true);
  local.close(3500);
  local.close(4500);
  local.close(5500);
  ride.sample(1, local.read(5500), 5500);
  ride.advance(5500);
  ride.record(settings, true, 60);
  assert(ride.turns == 4 && ride.pedalingMs == 3500 && ride.elapsedMs == 3500);
  assert(fabsf(ride.km(settings) - .020f) < .00001f);
  assert(fabsf(ride.kcal(settings) - .4144583f) < .00001f);

  BikeCanvas canvas;
  renderRide(canvas, settings, ride, Page::Time, 60, true, "RIDING");
  assert(canvas.labels.find("19:57 LEFT") != std::string::npos);
  renderRide(canvas, settings, ride, Page::Speed, 60, true, "RIDING");
  assert(canvas.labels.find("IN RANGE") != std::string::npos && canvas.lines == 2);
  renderRide(canvas, settings, ride, Page::Distance, 60, true, "RIDING");
  assert(canvas.labels.find("KM LEFT") != std::string::npos && canvas.lines == 2);
  renderRide(canvas, settings, ride, Page::Calories, 60, true, "RIDING");
  assert(canvas.labels.find("EST. ACTIVE KCAL") != std::string::npos && canvas.lines == 2);

  ride.sample(2, Reading{}, 5600);
  assert(ride.turns == 4 && ride.interrupted);
  ride.advance(8500);
  ride.record(settings, false, 0);
  renderRide(canvas, settings, ride, Page::Speed, 0, false, "FINDING SENSOR");
  assert(canvas.labels.find("--") != std::string::npos);
  for (uint32_t now = 11500; now <= 200500; now += 3000) {
    ride.advance(now);
    ride.record(settings, true, 60);
  }
  assert(ride.points() == Ride::HistorySize);
}
} // namespace
