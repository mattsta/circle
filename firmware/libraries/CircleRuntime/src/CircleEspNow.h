#pragma once
#include <Arduino.h>
#include <atomic>
#include "CircleWire.h"
#include "CircleRadioMetadata.h"
#include <esp_wifi.h>

namespace circle {
struct RadioPacket { uint8_t mac[6]; uint16_t size; uint8_t data[MaxFrame]; };

// One runtime-owned ESP-NOW interface per MCU, for the pinned Arduino 2.0.14 core.
// Queue saturation returns false / increments drops; callbacks never render or allocate.
class EspNowTransport {
public:
  static EspNowTransport& instance();
  bool begin(uint8_t channel, bool collectSignals=true);
  bool end();
  bool started() const { return started_; }
  bool configure(uint8_t channel, bool longRange, bool ofdm=false);
  uint8_t channel() const { return channel_; }
  bool longRange() const { return longRange_; }
  bool ofdm() const { return ofdm_; }
  bool signalReady() const { return signalReady_; }
  bool receiveSignal(SignalSample& sample);
  bool setCsi(bool enabled);
  bool receiveCsi(CsiSample& sample);
  uint32_t signalDrops() const { return signalDropped_.load(); }
  uint32_t csiDrops() const { return csiDropped_.load(); }
  uint32_t completed() const { return completed_.load(); }
  bool addPeer(const uint8_t mac[6], const uint8_t* localMasterKey = nullptr);
  bool send(const uint8_t mac[6], const uint8_t* data, size_t size);
  bool receive(RadioPacket& packet);
  bool busy() const { return pending_.load(); }
  uint32_t drops() const { return dropped_.load(); }
  uint32_t linkFailures() const { return failures_.load(); }
private:
  static void onReceive(const uint8_t* mac, const uint8_t* data, int size);
  static void onSend(const uint8_t* mac, int status);
  static void onSniff(void* data,wifi_promiscuous_pkt_type_t type);
  static void onCsi(void*,wifi_csi_info_t* info);
  EspNowTransport() = default;
  bool started_ = false;
  uint8_t channel_ = 0;
  bool longRange_ = false;
  bool ofdm_=false,signalReady_=false;
  SignalSample signals_[64]{};
  CsiSample csi_[4]{};
  std::atomic<uint8_t> signalHead_{0},signalTail_{0},csiHead_{0},csiTail_{0};
  std::atomic<uint32_t> signalDropped_{0},csiDropped_{0},completed_{0};
  RadioPacket queue_[32]{};
  std::atomic<uint8_t> head_{0}, tail_{0};
  std::atomic<bool> pending_{false};
  std::atomic<uint32_t> dropped_{0}, failures_{0};
};
}
