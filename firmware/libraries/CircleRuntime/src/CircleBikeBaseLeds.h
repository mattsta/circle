#pragma once

#include <driver/rmt.h>
#include <freertos/ringbuf.h>
#include <hal/gpio_ll.h>
#include <CircleBikeLights.h>

namespace circle::bike {

class BaseLeds {
public:
  void begin() {
    rmt_config_t tx = RMT_DEFAULT_CONFIG_TX(Pin, Transmitter);
    tx.clk_div = ClockDivider;
    tx.mem_block_num = FrameBlocks;
    status_ = rmt_config(&tx);
    if (status_ != ESP_OK) return;
    status_ = rmt_driver_install(Transmitter, 0, 0);
    if (status_ != ESP_OK) return;
    initReadback();
    status_ = rmt_set_gpio(Transmitter, RMT_MODE_TX, Pin, false);
    if (status_ != ESP_OK) return;
    gpio_ll_input_enable(&GPIO, Pin);
    delayMicroseconds(ResetUs);
    ready_ = true;
    update({});
  }

  void update(const LightFrame& frame) {
    if (!ready_ || (status_ == ESP_OK && sent_ && frame == shown_)) return;
    status_ = write(frame);
    if (status_ == ESP_OK) {
      shown_ = frame;
      sent_ = true;
    }
  }

  const char* status() const { return esp_err_to_name(status_); }
  const char* pinCheck() const { return pinCheck_; }
  unsigned litPixels() const {
    unsigned count = 0;
    for (uint32_t color : shown_.rgb) count += color != 0;
    return count;
  }

private:
  static constexpr gpio_num_t Pin = GPIO_NUM_48;
  static constexpr rmt_channel_t Transmitter = RMT_CHANNEL_0;
  static constexpr rmt_channel_t Receiver = RMT_CHANNEL_4;
  static constexpr uint8_t ClockDivider = 2; // 80 MHz APB, 25 ns per tick.
  static constexpr unsigned Bits = LightFrame::Pixels * 24;
  // Elecrow's NeoPixel driver for Arduino 3.x uses 400/800 ns and 800/400 ns.
  static constexpr unsigned ZeroHigh = 16;
  static constexpr unsigned OneHigh = 32;
  static constexpr unsigned BitPeriod = 48;
  static constexpr unsigned FrameBlocks = 3; // 144 symbols for data, latch and stop.
  static constexpr unsigned ResetUs = 300;
  static constexpr unsigned ResetHalf = ResetUs * 40 / 2;
  static constexpr unsigned RxIdle = 3200;
  const char* pinCheck_ = "not_run";
  esp_err_t status_ = ESP_ERR_INVALID_STATE;
  LightFrame shown_{};
  bool ready_ = false;
  bool sent_ = false;
  RingbufHandle_t capture_ = nullptr;

  esp_err_t write(const LightFrame& frame) {
    rmt_item32_t items[Bits + 1];
    unsigned index = 0;
    for (uint32_t rgb : frame.rgb) {
      const uint32_t grb = ((rgb & 0x00ff00) << 8) | ((rgb & 0xff0000) >> 8) | (rgb & 0xff);
      for (uint32_t mask = 1u << 23; mask != 0; mask >>= 1) {
        const unsigned high = grb & mask ? OneHigh : ZeroHigh;
        items[index++] = {{{high, 1, BitPeriod - high, 0}}};
      }
    }
    items[Bits] = {{{ResetHalf, 0, ResetHalf, 0}}};
    const bool receiving = capture_ && rmt_rx_start(Receiver, true) == ESP_OK;
    const esp_err_t sent = rmt_write_items(Transmitter, items, Bits + 1, true);
    if (receiving) {
      if (sent == ESP_OK) verifyCapture(items);
      else pinCheck_ = "tx_error";
      rmt_rx_stop(Receiver);
    } else if (capture_) {
      pinCheck_ = "rx_start_error";
    }
    return sent;
  }

  void initReadback() {
    rmt_config_t rx = RMT_DEFAULT_CONFIG_RX(Pin, Receiver);
    rx.clk_div = ClockDivider;
    rx.mem_block_num = FrameBlocks;
    rx.rx_config.filter_en = false;
    rx.rx_config.idle_threshold = RxIdle;
    if (rmt_config(&rx) != ESP_OK || rmt_driver_install(Receiver, 1024, 0) != ESP_OK) {
      pinCheck_ = "rx_setup_error";
      return;
    }
    if (rmt_get_ringbuf_handle(Receiver, &capture_) != ESP_OK || !capture_) {
      capture_ = nullptr;
      pinCheck_ = "rx_setup_error";
      rmt_driver_uninstall(Receiver);
    }
  }

  void verifyCapture(const rmt_item32_t* expected) {
    size_t bytes = 0;
    auto* items = static_cast<rmt_item32_t*>(xRingbufferReceive(capture_, &bytes, pdMS_TO_TICKS(2)));
    pinCheck_ = items ? (matchesFrame(expected, items, bytes / sizeof(*items)) ? "ok" : "waveform_error")
                      : "no_signal";
    if (items) vRingbufferReturnItem(capture_, items);
  }

  static bool matchesFrame(const rmt_item32_t* expected, const rmt_item32_t* items, size_t count) {
    unsigned bits = 0;
    unsigned lastLow = 0;
    for (size_t i = 0; i < count; ++i) {
      const unsigned widths[] = {items[i].duration0, items[i].duration1};
      const bool high[] = {bool(items[i].level0), bool(items[i].level1)};
      for (unsigned half = 0; half < 2; ++half) {
        if (!widths[half]) return bits == Bits;
        if (!high[half]) {
          lastLow = widths[half];
          continue;
        }
        if (bits == Bits || !matchesWidth(widths[half], expected[bits].duration0) ||
            (bits && !matchesWidth(lastLow, expected[bits - 1].duration1))) return false;
        ++bits;
      }
    }
    return bits == Bits;
  }

  static bool matchesWidth(unsigned measured, unsigned expected) {
    return measured + 3 >= expected && measured <= expected + 3;
  }
};

} // namespace circle::bike
