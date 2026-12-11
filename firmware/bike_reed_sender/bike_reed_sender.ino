#include <Arduino.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <CircleBikeReed.h>
#include <CircleEspNow.h>

namespace {
using namespace circle;
using namespace circle::bike;

constexpr gpio_num_t ReedPin = GPIO_NUM_4;
constexpr uint32_t IdleMs = 30000;
constexpr uint32_t RetryMs = 1000;

class ReedSender {
public:
  void begin() {
    Serial.setTxBufferSize(1024);
    Serial.setTxTimeoutMs(0);
    Serial.begin(115200);
    WiFi.persistent(false);
    reed_.begin(ReedPin);
    const uint32_t now = millis();
    lastActivity_ = now;
    attemptedRadio_ = attemptedSleep_ = now - RetryMs;
    feed_.begin(esp_random(), now);
  }

  void tick() {
    uint32_t now;
    const Reading reading = reed_.read(now);
    if (reading.turns != seenTurns_) {
      seenTurns_ = reading.turns;
      lastActivity_ = now;
    }
    if (uint32_t(now - lastActivity_) >= IdleMs) {
      report(reading, now);
      park(now);
      return;
    }
    transmit(reading, now);
    report(reading, now);
  }

private:
  ReedInput reed_;
  SenderFeed feed_;
  bool radioReady_ = false;
  uint32_t seenTurns_ = 0, lastActivity_ = 0, attemptedRadio_ = 0, attemptedSleep_ = 0;
  uint32_t reported_ = 0, sleeps_ = 0;
  esp_err_t sleepResult_ = ESP_OK;

  void transmit(const Reading& reading, uint32_t now) {
    auto& radio = EspNowTransport::instance();
    if (!radioReady_ && uint32_t(now - attemptedRadio_) >= RetryMs) {
      attemptedRadio_ = now;
      radioReady_ = (radio.started() || radio.begin(ReedChannel, false)) && radio.addPeer(ReedBroadcast);
      if (radioReady_) {
        // Re-read after starting Wi-Fi so the frame's age and tick agree.
        feed_.sendNext(now);
        return;
      }
    }
    if (!radioReady_ || radio.busy()) return;
    uint8_t frame[SenderFeed::FrameBytes];
    const size_t size = feed_.snapshot(reading, now, frame);
    if (size) radio.send(ReedBroadcast, frame, size);
  }

  void park(uint32_t now) {
    auto& radio = EspNowTransport::instance();
    if (radio.busy() || uint32_t(now - attemptedSleep_) < RetryMs) return;
    attemptedSleep_ = now;
    radioReady_ = false;
    if (!radio.end()) {
      sleepResult_ = ESP_FAIL;
      return;
    }

    const bool reedOpen = gpio_get_level(ReedPin);
    gpio_intr_disable(ReedPin);
    bool armedWake = false;
    bool wokeOnReed = false;
    if (reed_.read(now).turns == seenTurns_) {
      // If it stopped on the magnet, the opening should wake without counting.
      sleepResult_ = gpio_wakeup_enable(ReedPin, reedOpen ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
      armedWake = sleepResult_ == ESP_OK;
      if (armedWake) sleepResult_ = esp_sleep_enable_gpio_wakeup();
      if (sleepResult_ == ESP_OK) {
        sleepResult_ = esp_light_sleep_start();
        if (sleepResult_ == ESP_OK) {
          ++sleeps_;
          wokeOnReed = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO;
        }
      }
    }
    const bool levelChanged = reedOpen != bool(gpio_get_level(ReedPin));
    const uint32_t after = millis();
    if (armedWake) {
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
      gpio_wakeup_disable(ReedPin);
    }
    gpio_set_intr_type(ReedPin, GPIO_INTR_NEGEDGE);
    gpio_intr_enable(ReedPin);
    // This is the only GPIO wake source, even if a short pulse has already ended.
    if (reedOpen && (wokeOnReed || levelChanged)) reed_.wakeClosure(after, seenTurns_);
    attemptedSleep_ = after;
    attemptedRadio_ = after - RetryMs;
    if (wokeOnReed || levelChanged) lastActivity_ = after;
  }

  void report(const Reading& reading, uint32_t now) {
    if (uint32_t(now - reported_) < 1000 || Serial.availableForWrite() < 256) return;
    reported_ = now;
    Serial.printf("{\"app\":\"bike-reed-sender\",\"source_turns\":%lu,\"radio_ready\":%s,"
                  "\"light_sleeps\":%lu,\"sleep_result\":\"%s\"}\n",
                  static_cast<unsigned long>(reading.turns), radioReady_ ? "true" : "false",
                  static_cast<unsigned long>(sleeps_), esp_err_to_name(sleepResult_));
  }
};

ReedSender sender;
}

void setup();
void loop();

void setup() { sender.begin(); }
void loop() {
  sender.tick();
  delay(1);
}
