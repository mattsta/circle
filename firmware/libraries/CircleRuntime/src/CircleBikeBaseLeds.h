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
    tx.mem_block_num = 3; // Fit all 120 bits and the stop item in TX memory.
    status_ = rmt_config(&tx);
    if (status_ != ESP_OK) return;
    status_ = rmt_driver_install(Transmitter, 0, 0);
    if (status_ != ESP_OK) return;
    probePin();
    status_ = rmt_set_gpio(Transmitter, RMT_MODE_TX, Pin, false);
    ready_ = status_ == ESP_OK;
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
  static constexpr unsigned ZeroHigh = 16;
  static constexpr unsigned OneHigh = 32;
  static constexpr unsigned BitPeriod = 50;
  static constexpr unsigned RxIdle = 3200;
  const char* pinCheck_ = "not_run";
  esp_err_t status_ = ESP_ERR_INVALID_STATE;
  LightFrame shown_{};
  bool ready_ = false;
  bool sent_ = false;

  esp_err_t write(const LightFrame& frame) {
    rmt_item32_t items[Bits];
    unsigned index = 0;
    for (uint32_t rgb : frame.rgb) {
      const uint32_t grb = ((rgb & 0x00ff00) << 8) | ((rgb & 0xff0000) >> 8) | (rgb & 0xff);
      for (uint32_t mask = 1u << 23; mask != 0; mask >>= 1) {
        const unsigned high = grb & mask ? OneHigh : ZeroHigh;
        items[index++] = {{{high, 1, BitPeriod - high, 0}}};
      }
    }
    return rmt_write_items(Transmitter, items, Bits, true);
  }

  void probePin() {
    rmt_config_t rx = RMT_DEFAULT_CONFIG_RX(Pin, Receiver);
    rx.clk_div = ClockDivider;
    rx.mem_block_num = 3;
    rx.rx_config.filter_en = false;
    rx.rx_config.idle_threshold = RxIdle;
    if (rmt_config(&rx) != ESP_OK || rmt_driver_install(Receiver, 1024, 0) != ESP_OK) {
      pinCheck_ = "rx_setup_error";
      return;
    }
    RingbufHandle_t capture = nullptr;
    if (rmt_set_gpio(Transmitter, RMT_MODE_TX, Pin, false) != ESP_OK ||
        rmt_get_ringbuf_handle(Receiver, &capture) != ESP_OK || !capture ||
        !startCapture()) {
      pinCheck_ = "rx_start_error";
    } else if (write({}) != ESP_OK) {
      pinCheck_ = "tx_error";
    } else {
      size_t bytes = 0;
      auto* items = static_cast<rmt_item32_t*>(xRingbufferReceive(capture, &bytes, pdMS_TO_TICKS(20)));
      pinCheck_ = items ? (hasBlankFrame(items, bytes / sizeof(*items)) ? "ok" : "waveform_error")
                        : "no_signal";
      if (items) vRingbufferReturnItem(capture, items);
    }
    rmt_rx_stop(Receiver);
    rmt_driver_uninstall(Receiver);
  }

  static bool startCapture() {
    // Enable readback without changing the GPIO matrix's RMT output route.
    gpio_ll_input_enable(&GPIO, Pin);
    return rmt_rx_start(Receiver, true) == ESP_OK;
  }

  static bool hasBlankFrame(const rmt_item32_t* items, size_t count) {
    unsigned bits = 0;
    for (size_t i = 0; i < count; ++i) {
      const unsigned widths[] = {items[i].duration0, items[i].duration1};
      const bool high[] = {bool(items[i].level0), bool(items[i].level1)};
      for (unsigned half = 0; half < 2; ++half) {
        if (!high[half]) continue;
        if (widths[half] < ZeroHigh - 3 || widths[half] > ZeroHigh + 3) return false;
        ++bits;
      }
    }
    return bits == Bits;
  }
};

} // namespace circle::bike
