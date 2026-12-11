#pragma once
#include <CircleBikeBluetoothData.h>
#include <CircleBikeLights.h>
#include <CircleBikePower.h>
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
  IdlePower power;
  power.activity(1000);
  assert(!power.screenOff(60999) && power.screenOff(61000));
  assert(!power.sleepDue(300999) && power.sleepDue(301000));
  power.attemptedSleep(301000);
  assert(!power.sleepDue(330999) && power.sleepDue(331000));
  power.activity(331000);
  assert(!power.screenOff(331000) && !power.sleepDue(331000));
  assert(power.wakeCue(331199) && !power.wakeCue(331200));
  power.activity(UINT32_MAX - 30000);
  assert(!power.screenOff(29998) && power.screenOff(29999));

  PulseCounter wakeCounter;
  wakeCounter.close(1000);
  wakeCounter.wakeClosure(301000, 1);
  wakeCounter.close(301001); // A pending ISR for the same closure.
  wakeCounter.wakeClosure(301500, 1); // An ISR already counted the wake.
  const auto wakeReading = wakeCounter.read(301500);
  assert(wakeReading.turns == 2 && wakeReading.pedalingMs == 0);

  Ride sleepingRide;
  sleepingRide.toggle(1000, true);
  sleepingRide.skipSleep(6000, 3600000);
  sleepingRide.advance(3600500);
  assert(sleepingRide.running && sleepingRide.elapsedMs == 5500);
  sleepingRide.toggle(3600500, false);
  sleepingRide.skipSleep(3601000, 7200000);
  assert(!sleepingRide.running && sleepingRide.elapsedMs == 5500);

  uint8_t csc[CrankStream::Bytes];
  auto expectCrank = [&](const CrankStream& stream, uint16_t turns, uint16_t tick) {
    stream.encode(csc);
    assert(csc[0] == 2 && read16(csc + 1) == turns && read16(csc + 3) == tick);
  };
  CrankStream crank;
  Reading crankReading;
  crank.sample(crankReading, 62000, 62000);
  expectCrank(crank, 0, 0);
  crankReading.turns = 1; crankReading.ageMs = 10;
  crank.sample(crankReading, 63010, 63010);
  expectCrank(crank, 1, 64512);
  crankReading.turns = 2; crankReading.ageMs = 20;
  crank.sample(crankReading, 64020, 64032);
  expectCrank(crank, 2, 0);
  crank.sample(crankReading, 64320, 64500);
  expectCrank(crank, 2, 0);
  crankReading.turns = 65536;
  crank.sample(crankReading, 66020, 66025);
  expectCrank(crank, 0, 2048);
  crank.changeSource();
  crankReading.turns = UINT32_MAX;
  crank.sample(crankReading, UINT32_MAX - 100, 67050);
  expectCrank(crank, 0, 2048);
  crankReading.turns = 0; crankReading.ageMs = 0;
  crank.sample(crankReading, UINT32_MAX - 50, 68005);
  expectCrank(crank, 1, 4096);
  crankReading.turns = 1;
  crank.sample(crankReading, 949, 69200);
  expectCrank(crank, 2, 5120);
  assert(publishesBikeData(Mode::Wired, false, true));
  assert(publishesBikeData(Mode::Remote, false, true));
  assert(!publishesBikeData(Mode::Remote, false, false));
  assert(!publishesBikeData(Mode::Wired, true, true));
  assert(!publishesBikeData(Mode::Send, false, true));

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

  PulseCounter cadencePulses;
  Ride pace;
  cadencePulses.close(100);
  pace.sample(1, cadencePulses.read(100), 100);
  pace.toggle(100, true);
  cadencePulses.close(1100);
  pace.sample(1, cadencePulses.read(1100), 1100);
  assert(pace.cadence() == 60);
  cadencePulses.close(1600);
  pace.sample(1, cadencePulses.read(1600), 1600);
  assert(pace.cadence() == 80);
  pace.sample(1, cadencePulses.read(1700), 1700);
  assert(pace.cadence() == 80 && pace.cadence(650) == 80);
  assert(pace.cadence(900) == 60 && pace.cadence(3900) == 0);
  assert(pace.turns == 2 && pace.pedalingMs == 1500);
  cadencePulses.close(6600);
  pace.sample(1, cadencePulses.read(6600), 6600);
  assert(pace.cadence() == 0 && pace.turns == 3 && pace.pedalingMs == 1500);
  cadencePulses.close(7600);
  pace.sample(1, cadencePulses.read(7600), 7600);
  assert(pace.cadence() == 60);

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

  SenderFeed sender;
  RemoteFeed screen;
  uint8_t outgoing[SenderFeed::FrameBytes];
  sender.begin(42, 1000);
  Reading sensor;
  assert(sender.snapshot(sensor, 1000, outgoing) == sizeof(outgoing));
  assert(decode(outgoing, sizeof(outgoing), packet) && screen.receive(mac, packet, 1000));
  assert(sender.snapshot(sensor, 1249, outgoing) == 0);
  assert(sender.snapshot(sensor, 1250, outgoing) == sizeof(outgoing)); // Dropped on the air.
  assert(!screen.fresh(2500));
  sender.sendNext(60000); // Wake the radio without starting a new stream.
  sensor.turns = 3;
  sensor.pedalingMs = 1800;
  assert(sender.snapshot(sensor, 60000, outgoing) == sizeof(outgoing));
  assert(decode(outgoing, sizeof(outgoing), packet));
  assert(packet.header.session == 42 && packet.header.sequence == 2);
  assert(screen.receive(mac, packet, 60001) && screen.fresh(60001));
  assert(screen.reading.turns == 3 && screen.reading.pedalingMs == 1800);

  Settings defaults;
  Ride trial;
  assert(defaults.mode() == Mode::Wired && defaults.consoleCalories());
  uint8_t ftms[IndoorBikeData::Bytes], features[IndoorBikeData::FeatureBytes];
  IndoorBikeData::features(features);
  const uint8_t expectedFeatures[]{6, 16, 0, 0, 0, 0, 0, 0};
  assert(!memcmp(features, expectedFeatures, sizeof(features)));
  assert(IndoorBikeData::encode(ftms, trial, defaults, 60));
  const uint8_t idle[]{0x14, 0x08, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  assert(!memcmp(ftms, idle, sizeof(ftms)));
  trial.running = true;
  trial.turns = 10;
  trial.elapsedMs = 10000;
  assert(IndoorBikeData::encode(ftms, trial, defaults, 60));
  const uint8_t active[]{0x14, 0x08, 0x54, 0x06, 120, 0, 45, 0, 0, 10, 0};
  assert(!memcmp(ftms, active, sizeof(ftms)));
  trial.running = false;
  assert(IndoorBikeData::encode(ftms, trial, defaults, 60));
  const uint8_t paused[]{0x14, 0x08, 0, 0, 0, 0, 45, 0, 0, 10, 0};
  assert(!memcmp(ftms, paused, sizeof(ftms)));
  Settings uncalibrated;
  uncalibrated.values[Settings::Distance] = 0;
  assert(!IndoorBikeData::encode(ftms, trial, uncalibrated, 60));
  assert(!memcmp(ftms, paused, sizeof(ftms)));
  trial.turns = trial.elapsedMs = UINT64_MAX;
  assert(IndoorBikeData::encode(ftms, trial, defaults, 60));
  const uint8_t saturated[]{0x14, 0x08, 0, 0, 0, 0, 255, 255, 255, 255, 255};
  assert(!memcmp(ftms, saturated, sizeof(ftms)));
  trial.turns = 100;
  assert(fabsf(trial.km(defaults) - .45f) < .00001f);
  assert(fabsf(trial.kcal(defaults) - 6.7f) < .00001f);
  trial.turns = 200;
  assert(fabsf(trial.km(defaults) - .90f) < .00001f);
  assert(fabsf(trial.kcal(defaults) - 13.4f) < .00001f);

  Settings legacy;
  legacy.values[Settings::Source] = uint16_t(Mode::Demo);
  legacy.values[Settings::Distance] = 0;
  legacy.values[Settings::Effort] = uint16_t(EffortLevel::Off);
  legacy.values[Settings::TimeGoal] = 15;
  Settings migrated;
  migrated.restore(legacy, true);
  assert(migrated.mode() == Mode::Wired && migrated.values[Settings::TimeGoal] == 15);
  assert(migrated.metersPerTurn() == 4.5f && migrated.consoleCalories());
  legacy.values[Settings::Source] = uint16_t(Mode::Remote);
  legacy.values[Settings::Distance] = 72;
  legacy.values[Settings::Effort] = uint16_t(EffortLevel::Light);
  migrated.restore(legacy, true);
  assert(migrated.mode() == Mode::Remote && migrated.values[Settings::Distance] == 72);
  assert(migrated.effort() == EffortLevel::Light);
  legacy.values[Settings::Distance] = 0;
  legacy.values[Settings::Effort] = uint16_t(EffortLevel::Off);
  migrated.restore(legacy, false);
  assert(migrated.metersPerTurn() == 0 && !migrated.caloriesAvailable());

  DemoRide demo;
  assert(!demo.active());
  demo.enter(100, defaults);
  assert(!defaults.values[Settings::Cadence] && demo.settings.values[Settings::Cadence] == 80);
  assert(demo.settings.values[Settings::Width] == 10);
  LightPreview preview;
  constexpr uint32_t previewStart = 0xffffff00;
  preview.update(true, previewStart);
  for (auto pixel : preview.frame(previewStart).rgb) assert(pixel == 0x190000);
  preview.update(true, previewStart + 1000);
  for (auto pixel : preview.frame(previewStart + 1000).rgb) assert(pixel == 0x001900);
  for (auto pixel : preview.frame(previewStart + 2000).rgb) assert(pixel == 0x000019);
  const auto chase = preview.frame(previewStart + 3150);
  for (unsigned i = 0; i < LightFrame::Pixels; ++i) assert(chase.rgb[i] == (i == 1 ? 0x191919 : 0));
  assert(preview.frame(previewStart + 5250) == LightFrame{});
  assert(preview.frame(previewStart + 5750) == preview.frame(previewStart));
  preview.update(false, previewStart + 6000);
  assert(preview.frame(previewStart + 6000) == LightFrame{});
  preview.update(true, previewStart + 7000);
  for (auto pixel : preview.frame(previewStart + 7000).rgb) assert(pixel == 0x190000);
  demo.tick(100);
  demo.ride.toggle(100, true);
  demo.tick(1150);
  demo.tick(2200);
  assert(demo.active() && demo.ride.turns == 2 && demo.reading.rpm() > 0);
  demo.leave();
  assert(!demo.active() && trial.turns == 200);
  demo.enter(3000, defaults);
  assert(demo.active() && demo.ride.turns == 0 && !demo.ride.started);
  bool sawBelow = false, sawInRange = false, sawAbove = false;
  for (uint32_t now = 3020; now < 51000; now += 20) {
    demo.tick(now);
    const auto pace = demo.settings.pace(demo.ride.cadence());
    sawBelow |= pace == Pace::Below;
    sawInRange |= pace == Pace::InRange;
    sawAbove |= pace == Pace::Above;
  }
  assert(sawBelow && sawInRange && sawAbove);
  Settings customDemo;
  customDemo.values[Settings::Cadence] = 65;
  customDemo.values[Settings::Width] = 0;
  demo.enter(51000, customDemo);
  assert(demo.settings.values[Settings::Cadence] == 65 && demo.settings.values[Settings::Width] == 0);

  Settings settings;
  settings.values[Settings::Distance] = 50;
  settings.values[Settings::Mass] = 70;
  settings.values[Settings::Effort] = 2;
  settings.values[Settings::TimeGoal] = 20;
  settings.values[Settings::DistanceGoal] = 100;
  settings.values[Settings::CalorieGoal] = 50;
  settings.values[Settings::Cadence] = 60;

  assert(settings.pace(0) == Pace::Unset && settings.pace(49) == Pace::Below);
  assert(settings.pace(50) == Pace::InRange && settings.pace(70) == Pace::InRange);
  assert(settings.pace(71) == Pace::Above);
  Ride lightRide;
  lightRide.toggle(0, false);
  auto low = rideLights(lightRide, Pace::Below, BluetoothLight::Connected, false, false);
  auto fast = rideLights(lightRide, Pace::Above, BluetoothLight::Connected, false, false);
  auto inBand = rideLights(lightRide, Pace::InRange, BluetoothLight::Connected, false, false);
  auto lost = rideLights(lightRide, Pace::InRange, BluetoothLight::Connected, true, true);
  assert(low.rgb[0] && low.rgb[0] == inBand.rgb[0]);
  assert(low.rgb[1] && !low.rgb[2] && !low.rgb[4]);
  assert(fast.rgb[1] == fast.rgb[4] && fast.rgb[1] != low.rgb[1]);
  assert(inBand.rgb[1] && inBand.rgb[1] == inBand.rgb[4]);
  assert(lost.rgb[1] == low.rgb[1] && lost.rgb[4] == low.rgb[1] && !lost.rgb[2]);

  GoalLight goal;
  lightRide.elapsedMs = 1199000;
  assert(!goal.tick(lightRide, settings, 0xfffffff0));
  lightRide.elapsedMs = 1200000;
  assert(goal.tick(lightRide, settings, 0xfffffff1));
  const auto celebration = rideLights(lightRide, Pace::Below, BluetoothLight::Off, false, true);
  assert(celebration.rgb[0] && celebration.rgb[0] == celebration.rgb[4]);
  assert(goal.tick(lightRide, settings, 1184));
  assert(!goal.tick(lightRide, settings, 1185));
  assert(!goal.tick(lightRide, settings, 1186));
  lightRide = Ride{};
  assert(!goal.tick(lightRide, settings, 1187));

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
  renderExitDemo(canvas);
  assert(canvas.labels.find("EXIT DEMO") != std::string::npos);
  renderRide(canvas, defaults, trial, Page::Calories, 0, true, "PAUSED");
  assert(canvas.labels.find("13.4CONSOLE EST. KCAL") != std::string::npos);
  renderRide(canvas, settings, ride, Page::Time, 60, true, "RIDING");
  assert(canvas.labels.find("19:57 LEFT") != std::string::npos);
  renderRide(canvas, settings, ride, Page::Speed, 60, true, "RIDING");
  assert(canvas.labels.find("60 RPM / IN RANGE") != std::string::npos && canvas.lines == 2);
  assert(turnPage(Page::Speed, 1) == Page::Cadence && turnPage(Page::Cadence, 1) == Page::Distance);
  assert(turnPage(Page::Time, -1) == Page::Calories && turnPage(Page::Calories, 1) == Page::Time);
  renderRide(canvas, settings, ride, Page::Cadence, 60, true, "RIDING");
  assert(canvas.labels.find("CADENCE60RPMIN RANGE") != std::string::npos && canvas.lines == 2);
  renderRide(canvas, settings, ride, Page::Cadence, 0, true, "PAUSED");
  assert(canvas.labels.find("CADENCE0RPMTARGET 50-70") != std::string::npos);
  renderRide(canvas, settings, ride, Page::Cadence, 0, false, "SENSOR LOST");
  assert(canvas.labels.find("CADENCE--RPMSENSOR LOST") != std::string::npos);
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
