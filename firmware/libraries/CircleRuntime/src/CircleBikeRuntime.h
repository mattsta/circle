#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include "CircleBikeBluetooth.h"
#include "CircleBikeLights.h"
#include "CircleBikeRender.h"
#include "CircleEspNow.h"
#include "CircleInteraction.h"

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

class Runtime {
public:
  void begin(uint8_t reedPin) {
    if (prefs_.begin("circle-bike-v1", false)) {
      if (!loadSettings("settings-v2", false)) loadSettings("settings", true);
      bluetoothEnabled_ = prefs_.getBool("bluetooth", false);
      lightsEnabled_ = prefs_.getBool("ride-lights", true);
    }
    reed_.begin(reedPin);
    setSource();
  }

  void press(bool down, uint32_t now) {
    auto event = button_.update(down, now);
    if (event != PressGesture::None) action_ = event;
  }

  void rotate(int turn) {
    if (!turn) return;
    if (!menu_) {
      page_ = Page((int(page_) + turn % 4 + 4) % 4);
    } else if (demo_.active()) {
      return; // The demo menu has only one action.
    } else if (editing_) {
      const uint8_t item = menuItem();
      const int increment = item == Settings::CalorieGoal ? 5 : 1;
      const bool choice = item == Settings::Source || item == Settings::Effort;
      const int next = draft_ + (choice ? turn : dial_.accelerate(turn, millis())) * increment;
      const int limit = Settings::maximum(Settings::Field(item));
      draft_ = next < 0 ? 0 : next > limit ? limit : next;
    } else {
      menuIndex_ = (int(menuIndex_) + turn % MenuItems + MenuItems) % MenuItems;
    }
  }

  void tick(uint32_t now) {
    const Mode mode = settings_.mode();
    if (mode == Mode::Remote) receive(now);
    else reading_ = reed_.read(now);
    if (mode == Mode::Send) send(now);
    if (mode == Mode::Wired) {
      ride_.sample(1, reading_, now);
      crank_.sample(reading_, now, now);
    }
    ride_.advance(now);
    if (demo_.active()) demo_.tick(now);
    if (action_ != PressGesture::None) handleButton(now);
    const bool ready = available(now);
    const float rpm = cadence(now);
    activeRide().record(activeSettings(), ready, rpm);
    bluetooth_.tick(now, publishesBikeData(source(), demo_.active(), ready), crank_, ride_, settings_, rpm);
  }

  LightFrame lights(uint32_t now) {
    const Ride& currentRide = activeRide();
    const Settings& currentSettings = activeSettings();
    auto& notice = demo_.active() ? demoGoal_ : liveGoal_;
    const bool goal = notice.tick(currentRide, currentSettings, now);
    const bool preview = demo_.active() ? !menu_ && !currentRide.started : menu_ && menuItem() == LightsSetup;
    lightPreview_.update(lightsEnabled_ && preview, now);
    if (!lightsEnabled_) return {};
    if (preview) return lightPreview_.frame(now);
    BluetoothLight link = BluetoothLight::Off;
    if (!demo_.active() && bluetooth_.ready())
      link = bluetooth_.connected() ? BluetoothLight::Connected : BluetoothLight::Ready;
    return rideLights(currentRide, currentSettings.pace(cadence(now)), link,
                      source() == Mode::Remote && !available(now), goal);
  }

  template<class Canvas>
  void render(Canvas& canvas, uint32_t now) const {
    if (menu_) {
      if (demo_.active()) renderExitDemo(canvas);
      else renderMenu(canvas);
    } else if (source() == Mode::Send) {
      canvas.fillScreen(Black);
      centered(canvas, "REED SENDER", 42, 2, Blue);
      char count[16];
      snprintf(count, sizeof(count), "%lu", static_cast<unsigned long>(reading_.turns));
      centered(canvas, count, 80, strlen(count) > 9 ? 2 : 3);
      centered(canvas, "PEDAL TURNS", 113, 2, Muted);
      centered(canvas, radioReady_ ? "CHANNEL 6" : "RADIO ERROR", 152, 2);
      centered(canvas, "HOLD: SETUP", 186, 2, Muted);
    } else {
      renderRide(canvas, activeSettings(), activeRide(), page_, cadence(now), available(now), status(now));
    }
  }

  void report(uint32_t now, const char* lightStatus, const char* lightPinCheck, unsigned litPixels) {
    if (uint32_t(now - reported_) < 1000 || Serial.availableForWrite() < 448) return;
    reported_ = now;
    const bool ready = available(now);
    char rpm[16];
    if (ready) snprintf(rpm, sizeof(rpm), "%.1f", cadence(now));
    else strcpy(rpm, "null");
    const Ride& ride = activeRide();
    Serial.printf("{\"app\":\"bike-computer\",\"source\":\"%s\",\"source_ready\":%s,"
                  "\"rpm\":%s,\"source_turns\":%lu,\"ride_turns\":%llu,\"elapsed_ms\":%llu,"
                  "\"pedaling_ms\":%llu,\"interrupted\":%s,\"meters_per_turn\":%.1f,\"calorie_model\":\"%s\","
                  "\"bluetooth\":\"%s\",\"base_led_tx\":\"%s\",\"base_led_gpio48\":\"%s\","
                  "\"base_led_pixels\":%u}\n",
                  sourceName(source()), ready ? "true" : "false", rpm,
                  static_cast<unsigned long>((demo_.active() ? demo_.reading : reading_).turns),
                  static_cast<unsigned long long>(ride.turns), static_cast<unsigned long long>(ride.elapsedMs),
                  static_cast<unsigned long long>(ride.pedalingMs), ride.interrupted ? "true" : "false",
                  settings_.metersPerTurn(), settings_.consoleCalories() ? "console" :
                                            settings_.caloriesAvailable() ? "effort" : "off", bluetooth_.state(),
                  lightStatus, lightPinCheck, litPixels);
  }

private:
  enum : uint8_t { TryDemo = Settings::Fields, BluetoothSetup, LightsSetup, Reset, Done, MenuItems };
  static constexpr uint8_t Channel = 6;
  ReedInput reed_;
  DemoRide demo_;
  LightPreview lightPreview_;
  RemoteFeed remote_;
  Reading reading_;
  Settings settings_;
  Ride ride_;
  Bluetooth bluetooth_;
  CrankStream crank_;
  GoalLight demoGoal_, liveGoal_;
  Preferences prefs_;
  PressGesture button_;
  DialMotion dial_;
  PressGesture::Event action_ = PressGesture::None;
  Page page_ = Page::Time;
  bool menu_ = false, editing_ = false, radioStarted_ = false, radioReady_ = false, saveFailed_ = false;
  bool bluetoothEnabled_ = false, lightsEnabled_ = true;
  uint8_t menuIndex_ = 0;
  uint16_t draft_ = 0, sequence_ = 0;
  uint32_t session_ = 0, sent_ = 0, reported_ = 0;

  bool loadSettings(const char* key, bool legacy) {
    Settings saved;
    if (prefs_.getBytesLength(key) != sizeof(saved.values) ||
        prefs_.getBytes(key, saved.values, sizeof(saved.values)) != sizeof(saved.values)) return false;
    settings_.restore(saved, legacy);
    return true;
  }

  uint8_t menuItem() const {
    const uint8_t order[]{Settings::Source, TryDemo, BluetoothSetup, LightsSetup, Settings::Distance,
                         Settings::Mass, Settings::Effort, Settings::TimeGoal, Settings::DistanceGoal,
                         Settings::CalorieGoal, Settings::Cadence, Settings::Width, Reset, Done};
    return order[menuIndex_];
  }

  Mode source() const { return demo_.active() ? Mode::Demo : settings_.mode(); }
  Ride& activeRide() { return demo_.active() ? demo_.ride : ride_; }
  const Ride& activeRide() const { return demo_.active() ? demo_.ride : ride_; }
  const Settings& activeSettings() const { return demo_.active() ? demo_.settings : settings_; }

  void setSource() {
    const Mode mode = settings_.mode();
    remote_ = RemoteFeed{};
    reading_ = Reading{};
    crank_.changeSource();
    bluetooth_.enable(bluetoothEnabled_ && mode != Mode::Send);
    if (mode != Mode::Remote && mode != Mode::Send) return;
    auto& radio = EspNowTransport::instance();
    if (!radioStarted_) radioStarted_ = radio.begin(Channel);
    radioReady_ = radioStarted_;
    if (mode == Mode::Send && radioReady_) {
      const uint8_t broadcast[]{255, 255, 255, 255, 255, 255};
      radioReady_ = radio.addPeer(broadcast);
      session_ = esp_random();
      if (!session_) session_ = 1;
      sequence_ = 0;
    }
    RadioPacket packet;
    for (int i = 0; i < 32 && radio.receive(packet); ++i) {}
  }

  void receive(uint32_t now) {
    if (!radioReady_) return;
    RadioPacket packet;
    for (int i = 0; i < 32 && EspNowTransport::instance().receive(packet); ++i) {
      View view{};
      const auto previousSession = remote_.session;
      if (!decode(packet.data, packet.size, view) || !remote_.receive(packet.mac, view, now)) continue;
      reading_ = remote_.reading;
      if (remote_.session != previousSession) crank_.changeSource();
      crank_.sample(reading_, view.header.tick, now);
      ride_.sample(remote_.session, reading_, now);
    }
  }

  void send(uint32_t now) {
    auto& radio = EspNowTransport::instance();
    if (!radioReady_ || radio.busy() || uint32_t(now - sent_) < 250) return;
    sent_ = now;
    uint8_t payload[Reading::Bytes], frame[Overhead + Reading::Bytes];
    reading_.encode(payload);
    const uint8_t broadcast[]{255, 255, 255, 255, 255, 255};
    const Header header{Kind::State, 0, AppId, 2, session_, sequence_++, now};
    const size_t size = encode(header, payload, sizeof(payload), frame, sizeof(frame));
    radio.send(broadcast, frame, size);
  }

  bool available(uint32_t now) const { return source() != Mode::Remote || remote_.fresh(now); }

  float cadence(uint32_t now) const {
    if (!available(now)) return 0;
    const Mode mode = source();
    if (mode == Mode::Send) return reading_.rpm();
    return activeRide().cadence(mode == Mode::Remote ? uint32_t(now - remote_.heard) : 0);
  }

  const char* status(uint32_t now) const {
    if (demo_.active()) return demo_.ride.running ? "DEMO / HOLD" : "DEMO / CLICK";
    if (saveFailed_) return "SAVE FAILED";
    if (settings_.mode() == Mode::Remote && !radioReady_) return "RADIO ERROR";
    if (!available(now)) return remote_.session ? "SENSOR LOST" : "FINDING SENSOR";
    if (ride_.interrupted) return "SENSOR RESET";
    return ride_.running ? "RIDING" : ride_.started ? "PAUSED" : "CLICK TO START";
  }

  void handleButton(uint32_t now) {
    const auto action = action_;
    action_ = PressGesture::None;
    if (action == PressGesture::Long) {
      if (editing_) { editing_ = false; return; }
      if (activeRide().running) activeRide().toggle(now, false);
      menu_ = !menu_;
      if (menu_) menuIndex_ = 0;
      return;
    }
    if (!menu_) {
      if (source() != Mode::Send) activeRide().toggle(now, source() != Mode::Remote);
      return;
    }
    if (demo_.active()) { demo_.leave(); menu_ = false; return; }
    const uint8_t item = menuItem();
    if (item == TryDemo) { demo_.enter(now, settings_); menu_ = false; return; }
    if (item == BluetoothSetup) {
      if (settings_.mode() == Mode::Send) return;
      bluetoothEnabled_ = !bluetoothEnabled_;
      bluetooth_.enable(bluetoothEnabled_);
      saveFailed_ = prefs_.putBool("bluetooth", bluetoothEnabled_) != 1;
      return;
    }
    if (item == LightsSetup) {
      lightsEnabled_ = !lightsEnabled_;
      saveFailed_ = prefs_.putBool("ride-lights", lightsEnabled_) != 1;
      return;
    }
    if (item == Done) { menu_ = false; return; }
    if (item == Reset) { ride_ = Ride{}; menu_ = false; return; }
    if (ride_.started && item <= Settings::Effort) return;
    if (editing_) {
      editing_ = false;
      if (settings_.values[item] == draft_) return;
      settings_.values[item] = draft_;
      saveFailed_ = prefs_.putBytes("settings-v2", settings_.values, sizeof(settings_.values)) != sizeof(settings_.values);
      if (item == Settings::Source) setSource();
    } else {
      draft_ = settings_.values[item];
      editing_ = true;
    }
  }

  template<class Canvas>
  void renderMenu(Canvas& canvas) const {
    const uint8_t item = menuItem();
    const char* labels[]{"INPUT", "METERS / TURN", "RIDER MASS", "CALORIE MODEL", "TIME GOAL", "DISTANCE GOAL",
                         "CALORIE GOAL", "TARGET CADENCE", "BAND HALF WIDTH", "TRY DEMO", "BLUETOOTH", "RIDE LIGHTS",
                         "RESET RIDE", "DONE"};
    canvas.fillScreen(Black);
    centered(canvas, "SETUP", 37, 2, Blue);
    centered(canvas, labels[item], 65, 2);
    char text[22]{};
    if (item < Settings::Fields) {
      const int v = editing_ ? draft_ : settings_.values[item];
      const char* effort[]{"OFF", "LIGHT", "MODERATE", "HARD", "CONSOLE"};
      const char* units[]{"", "", "KG", "", "MIN", "", "KCAL", "RPM", "RPM"};
      if (item == Settings::Source) snprintf(text, sizeof(text), "%s", sourceName(Mode(v)));
      else if (item == Settings::Effort) snprintf(text, sizeof(text), "%s", effort[v]);
      else if (!v && item != Settings::Width) snprintf(text, sizeof(text), "OFF");
      else if (item == Settings::Distance || item == Settings::DistanceGoal)
        snprintf(text, sizeof(text), "%.1f %s", v / 10.f, item == Settings::Distance ? "M" : "KM");
      else snprintf(text, sizeof(text), "%d %s", v, units[item]);
    }
    if (item == BluetoothSetup || item == LightsSetup) {
      const bool allowed = item == LightsSetup || settings_.mode() != Mode::Send;
      const bool on = item == LightsSetup ? lightsEnabled_ : bluetoothEnabled_;
      centered(canvas, !allowed ? "DISPLAY ONLY" : on ? "ON" : "OFF", 104, 2);
      if (item == LightsSetup && on) centered(canvas, "RGB / WHITE TEST", 126, 2, Muted);
      if (allowed) centered(canvas, on ? "CLICK TO TURN OFF" : "CLICK TO TURN ON", 151, 2, Muted);
      centered(canvas, "HOLD TO EXIT", 179, 2, Muted);
      return;
    }
    centered(canvas, text, 104, 3, editing_ ? Green : White);
    const char* note = ride_.started && item <= Settings::Effort ? "RESET TO EDIT" :
                       item == TryDemo ? "CLICK TO PREVIEW" :
                       editing_ ? "TURN TO ADJUST" : "TURN TO BROWSE";
    centered(canvas, note, 151, 2, Muted);
    centered(canvas, editing_ ? "CLICK TO SAVE" : "HOLD TO EXIT", 179, 2, Muted);
  }
};
}} // namespace circle::bike
