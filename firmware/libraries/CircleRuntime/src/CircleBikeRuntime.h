#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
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
  void begin() {
    const char* key = "settings";
    if (prefs_.begin("circle-bike-v1", false) && prefs_.getBytesLength(key) == sizeof(settings_.values)) {
      Settings saved;
      if (prefs_.getBytes(key, saved.values, sizeof(saved.values)) == sizeof(saved.values)) {
        for (uint8_t i = 0; i < Settings::Fields; ++i) {
          if (saved.values[i] <= Settings::maximum(Settings::Field(i))) settings_.values[i] = saved.values[i];
        }
      }
    }
    reed_.begin(39); // External I2C SCL on the CrowPanel 1.28, separate from the touch bus.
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
    } else if (editing_) {
      const int increment = item_ == Settings::CalorieGoal ? 5 : 1;
      const bool choice = item_ == Settings::Source || item_ == Settings::Effort;
      const int next = draft_ + (choice ? turn : dial_.accelerate(turn, millis())) * increment;
      const int limit = Settings::maximum(Settings::Field(item_));
      draft_ = next < 0 ? 0 : next > limit ? limit : next;
    } else {
      item_ = (int(item_) + turn % MenuItems + MenuItems) % MenuItems;
    }
  }

  void tick(uint32_t now) {
    const Mode mode = settings_.mode();
    if (mode == Mode::Remote) receive(now);
    else if (mode == Mode::Demo) {
      const uint32_t intervals[]{1050, 750, 580};
      const uint32_t phase = uint32_t(now - demoStart_) / 12000 % 4;
      if (phase < 3 && uint32_t(now - demoEdge_) >= intervals[phase]) {
        demoEdge_ = now;
        demo_.close(now);
      }
      reading_ = demo_.read(now);
    } else reading_ = reed_.read(now);
    if (mode == Mode::Send) send(now);
    if (mode == Mode::Wired || mode == Mode::Demo) ride_.sample(1, reading_, now);
    ride_.advance(now);
    if (action_ != PressGesture::None) handleButton(now);
    ride_.record(settings_, available(now), cadence(now));
  }

  template<class Canvas>
  void render(Canvas& canvas, uint32_t now) const {
    if (menu_) {
      renderMenu(canvas);
    } else if (settings_.mode() == Mode::Send) {
      canvas.fillScreen(Black);
      centered(canvas, "REED SENDER", 42, 2, Blue);
      char count[16];
      snprintf(count, sizeof(count), "%lu", static_cast<unsigned long>(reading_.turns));
      centered(canvas, count, 80, strlen(count) > 9 ? 2 : 3);
      centered(canvas, "PEDAL TURNS", 113, 2, Muted);
      centered(canvas, radioReady_ ? "CHANNEL 6" : "RADIO ERROR", 152, 2);
      centered(canvas, "HOLD: SETUP", 186, 2, Muted);
    } else {
      renderRide(canvas, settings_, ride_, page_, cadence(now), available(now), status(now));
    }
  }

  void report(uint32_t now) {
    if (uint32_t(now - reported_) < 1000 || Serial.availableForWrite() < 256) return;
    reported_ = now;
    const bool ready = available(now);
    char rpm[16];
    if (ready) snprintf(rpm, sizeof(rpm), "%.1f", cadence(now));
    else strcpy(rpm, "null");
    Serial.printf("{\"app\":\"bike-computer\",\"source\":\"%s\",\"source_ready\":%s,"
                  "\"rpm\":%s,\"source_turns\":%lu,\"ride_turns\":%llu,\"elapsed_ms\":%llu,"
                  "\"pedaling_ms\":%llu,\"interrupted\":%s}\n", sourceName(settings_.mode()),
                  ready ? "true" : "false", rpm, static_cast<unsigned long>(reading_.turns),
                  static_cast<unsigned long long>(ride_.turns), static_cast<unsigned long long>(ride_.elapsedMs),
                  static_cast<unsigned long long>(ride_.pedalingMs), ride_.interrupted ? "true" : "false");
  }

private:
  enum : uint8_t { Reset = Settings::Fields, Done, MenuItems };
  static constexpr uint8_t Channel = 6;
  ReedInput reed_;
  PulseCounter demo_;
  RemoteFeed remote_;
  Reading reading_;
  Settings settings_;
  Ride ride_;
  Preferences prefs_;
  PressGesture button_;
  DialMotion dial_;
  PressGesture::Event action_ = PressGesture::None;
  Page page_ = Page::Time;
  bool menu_ = false, editing_ = false, radioStarted_ = false, radioReady_ = false, saveFailed_ = false;
  uint8_t item_ = 0;
  uint16_t draft_ = 0, sequence_ = 0;
  uint32_t session_ = 0, sent_ = 0, reported_ = 0, demoStart_ = 0, demoEdge_ = 0;

  void setSource() {
    const Mode mode = settings_.mode();
    demo_ = PulseCounter{};
    demoStart_ = demoEdge_ = millis();
    remote_ = RemoteFeed{};
    reading_ = Reading{};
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
      if (!decode(packet.data, packet.size, view) || !remote_.receive(packet.mac, view, now)) continue;
      reading_ = remote_.reading;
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

  bool available(uint32_t now) const { return settings_.mode() != Mode::Remote || remote_.fresh(now); }

  float cadence(uint32_t now) const {
    if (!available(now)) return 0;
    return reading_.rpm(settings_.mode() == Mode::Remote ? uint32_t(now - remote_.heard) : 0);
  }

  const char* status(uint32_t now) const {
    if (saveFailed_) return "SAVE FAILED";
    if (settings_.mode() == Mode::Remote && !radioReady_) return "RADIO ERROR";
    if (!available(now)) return remote_.session ? "SENSOR LOST" : "FINDING SENSOR";
    if (ride_.interrupted) return "SENSOR RESET";
    if (settings_.mode() == Mode::Demo) return ride_.running ? "DEMO / RIDING" : "DEMO / CLICK";
    return ride_.running ? "RIDING" : ride_.started ? "PAUSED" : "CLICK TO START";
  }

  void handleButton(uint32_t now) {
    const auto action = action_;
    action_ = PressGesture::None;
    if (action == PressGesture::Long) {
      if (editing_) { editing_ = false; return; }
      if (ride_.running) ride_.toggle(now, false);
      menu_ = !menu_;
      if (menu_) item_ = 0;
      return;
    }
    if (!menu_) {
      if (settings_.mode() != Mode::Send) ride_.toggle(now, settings_.mode() != Mode::Remote);
      return;
    }
    if (item_ == Done) { menu_ = false; return; }
    if (item_ == Reset) { ride_ = Ride{}; menu_ = false; return; }
    if (ride_.started && item_ <= Settings::Effort) return;
    if (editing_) {
      editing_ = false;
      if (settings_.values[item_] == draft_) return;
      settings_.values[item_] = draft_;
      saveFailed_ = prefs_.putBytes("settings", settings_.values, sizeof(settings_.values)) != sizeof(settings_.values);
      if (item_ == Settings::Source) setSource();
    } else {
      draft_ = settings_.values[item_];
      editing_ = true;
    }
  }

  template<class Canvas>
  void renderMenu(Canvas& canvas) const {
    const char* labels[]{"INPUT", "METERS / TURN", "RIDER MASS", "EFFORT", "TIME GOAL", "DISTANCE GOAL",
                         "CALORIE GOAL", "TARGET CADENCE", "BAND HALF WIDTH", "RESET RIDE", "DONE"};
    canvas.fillScreen(Black);
    centered(canvas, "SETUP", 37, 2, Blue);
    centered(canvas, labels[item_], 65, 2);
    char text[22]{};
    if (item_ < Settings::Fields) {
      const int v = editing_ ? draft_ : settings_.values[item_];
      const char* effort[]{"OFF", "LIGHT", "MODERATE", "HARD"};
      const char* units[]{"", "", "KG", "", "MIN", "", "KCAL", "RPM", "RPM"};
      if (item_ == Settings::Source) snprintf(text, sizeof(text), "%s", sourceName(Mode(v)));
      else if (item_ == Settings::Effort) snprintf(text, sizeof(text), "%s", effort[v]);
      else if (!v && item_ != Settings::Width) snprintf(text, sizeof(text), "OFF");
      else if (item_ == Settings::Distance || item_ == Settings::DistanceGoal)
        snprintf(text, sizeof(text), "%.1f %s", v / 10.f, item_ == Settings::Distance ? "M" : "KM");
      else snprintf(text, sizeof(text), "%d %s", v, units[item_]);
    }
    centered(canvas, text, 104, 3, editing_ ? Green : White);
    const char* note = ride_.started && item_ <= Settings::Effort ? "RESET TO EDIT" :
                       editing_ ? "TURN TO ADJUST" : "TURN TO BROWSE";
    centered(canvas, note, 151, 2, Muted);
    centered(canvas, editing_ ? "CLICK TO SAVE" : "HOLD TO EXIT", 179, 2, Muted);
  }
};
}} // namespace circle::bike
