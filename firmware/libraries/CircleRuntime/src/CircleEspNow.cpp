#include "CircleEspNow.h"
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

namespace circle {
EspNowTransport& EspNowTransport::instance() { static EspNowTransport transport; return transport; }

bool EspNowTransport::begin(uint8_t channel, bool collectSignals) {
  if (started_ || channel<1 || channel>14) return false;
  if (WiFi.getMode()==WIFI_OFF && !WiFi.mode(WIFI_STA)) return false;
  if (WiFi.getMode()!=WIFI_STA) return false;
  uint8_t current=0; wifi_second_chan_t secondary;
  if (WiFi.status()==WL_CONNECTED) {
    if (esp_wifi_get_channel(&current,&secondary)!=ESP_OK || current!=channel) return false;
  } else {
    // Factory demos may leave remembered AP credentials. Background reconnection
    // can scan/change channels underneath ESP-NOW; this transport owns a fixed channel.
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    if (esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK) return false;
  }
  if (esp_wifi_set_ps(WIFI_PS_NONE)!=ESP_OK) return false;
  if (esp_now_init()!=ESP_OK) return false;
  if (esp_now_register_recv_cb(onReceive)!=ESP_OK) { esp_now_deinit(); return false; }
  auto callback=[](const uint8_t* mac, esp_now_send_status_t status) { onSend(mac,int(status)); };
  if (esp_now_register_send_cb(callback)!=ESP_OK) {
    esp_now_unregister_recv_cb(); esp_now_deinit(); return false;
  }
  channel_=channel;
  started_=true;
  if (collectSignals) {
    wifi_promiscuous_filter_t filter{}; filter.filter_mask=WIFI_PROMIS_FILTER_MASK_MGMT;
    signalReady_=esp_wifi_set_promiscuous_filter(&filter)==ESP_OK &&
      esp_wifi_set_promiscuous_rx_cb(onSniff)==ESP_OK && esp_wifi_set_promiscuous(true)==ESP_OK;
  }
  return true;
}

bool EspNowTransport::end() {
  if (started_ && esp_now_deinit()!=ESP_OK) return false;
  started_=false;
  if (!WiFi.mode(WIFI_OFF)) return false;
  head_.store(0); tail_.store(0);
  signalHead_.store(0); signalTail_.store(0);
  csiHead_.store(0); csiTail_.store(0);
  pending_.store(false);
  signalReady_=longRange_=ofdm_=false;
  return true;
}

bool EspNowTransport::addPeer(const uint8_t mac[6], const uint8_t* key) {
  if (!started_ || !mac) return false;
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr,mac,6);
  peer.channel=channel_;
  peer.ifidx=WIFI_IF_STA;
  peer.encrypt=key!=nullptr;
  if (key) memcpy(peer.lmk,key,16);
  return (esp_now_is_peer_exist(mac) ? esp_now_mod_peer(&peer) : esp_now_add_peer(&peer))==ESP_OK;
}

bool EspNowTransport::configure(uint8_t channel, bool longRange, bool ofdm) {
  if (!started_ || busy() || channel<1 || channel>11 || WiFi.status()==WL_CONNECTED) return false;
  uint8_t protocols=WIFI_PROTOCOL_11B|WIFI_PROTOCOL_11G|WIFI_PROTOCOL_11N;
  if (longRange) protocols|=WIFI_PROTOCOL_LR;
  if (esp_wifi_set_protocol(WIFI_IF_STA,protocols)!=ESP_OK ||
      esp_wifi_set_channel(channel,WIFI_SECOND_CHAN_NONE)!=ESP_OK ||
      esp_wifi_config_espnow_rate(WIFI_IF_STA,ofdm?WIFI_PHY_RATE_6M:longRange?WIFI_PHY_RATE_LORA_250K:WIFI_PHY_RATE_1M_L)!=ESP_OK) return false;
  channel_=channel; longRange_=longRange; ofdm_=ofdm;
  esp_now_peer_info_t peer{};
  // esp_now_fetch_peer deliberately skips broadcast peers in the pinned SDK.
  const uint8_t broadcast[]={255,255,255,255,255,255};
  if(esp_now_is_peer_exist(broadcast)) {
    if(esp_now_get_peer(broadcast,&peer)!=ESP_OK)return false;
    peer.channel=channel;
    if(esp_now_mod_peer(&peer)!=ESP_OK)return false;
  }
  bool first=true;
  for(uint8_t budget=0;budget<20 && esp_now_fetch_peer(first,&peer)==ESP_OK;++budget) {
    first=false; peer.channel=channel;
    if (esp_now_mod_peer(&peer)!=ESP_OK) return false;
  }
  return true;
}

bool EspNowTransport::send(const uint8_t mac[6], const uint8_t* data, size_t size) {
  View view{};
  if (!started_ || !mac || !decode(data,size,view) || pending_.exchange(true)) return false;
  if (esp_now_send(mac,data,size)!=ESP_OK) { pending_=false; return false; }
  return true; // Queued at the radio layer. This is not an application ACK.
}

void EspNowTransport::onReceive(const uint8_t* mac, const uint8_t* data, int size) {
  auto& self=instance();
  if (!mac || !data || size<int(Overhead) || size>int(MaxFrame)) { ++self.dropped_; return; }
  uint8_t head=self.head_.load(std::memory_order_relaxed);
  if (uint8_t(head-self.tail_.load(std::memory_order_acquire))>=32) { ++self.dropped_; return; }
  auto& slot=self.queue_[head%32];
  memcpy(slot.mac,mac,6); memcpy(slot.data,data,size); slot.size=uint16_t(size);
  self.head_.store(uint8_t(head+1),std::memory_order_release);
}

bool EspNowTransport::receive(RadioPacket& packet) {
  uint8_t tail=tail_.load(std::memory_order_relaxed);
  if (tail==head_.load(std::memory_order_acquire)) return false;
  packet=queue_[tail%32];
  tail_.store(uint8_t(tail+1),std::memory_order_release);
  View view{};
  if (!decode(packet.data,packet.size,view)) { ++dropped_; return false; }
  return true;
}

void EspNowTransport::onSend(const uint8_t*, int status) {
  auto& self=instance();
  if (status!=ESP_NOW_SEND_SUCCESS) ++self.failures_;
  ++self.completed_;
  self.pending_.store(false);
}

void EspNowTransport::onSniff(void* buffer,wifi_promiscuous_pkt_type_t type) {
  if(!buffer || type!=WIFI_PKT_MGMT) return;
  const auto* packet=static_cast<const wifi_promiscuous_pkt_t*>(buffer);
  if(packet->rx_ctrl.rx_state) return;
  SignalSample sample;
  if(!espNowSignal(packet->payload,packet->rx_ctrl.sig_len,packet->rx_ctrl.rssi,
                   packet->rx_ctrl.channel,millis(),sample)) return;
  auto& self=instance(); uint8_t head=self.signalHead_.load(std::memory_order_relaxed);
  if(uint8_t(head-self.signalTail_.load(std::memory_order_acquire))>=64) { ++self.signalDropped_; return; }
  self.signals_[head%64]=sample;
  self.signalHead_.store(uint8_t(head+1),std::memory_order_release);
}

bool EspNowTransport::receiveSignal(SignalSample& sample) {
  uint8_t tail=signalTail_.load(std::memory_order_relaxed);
  if(tail==signalHead_.load(std::memory_order_acquire)) return false;
  sample=signals_[tail%64]; signalTail_.store(uint8_t(tail+1),std::memory_order_release); return true;
}

bool EspNowTransport::setCsi(bool enabled) {
  if(!started_) return false;
  if(enabled) {
    wifi_csi_config_t config{};
    config.lltf_en=true; config.htltf_en=true; config.stbc_htltf2_en=true; config.ltf_merge_en=true;
    if(esp_wifi_set_csi_config(&config)!=ESP_OK || esp_wifi_set_csi_rx_cb(onCsi,nullptr)!=ESP_OK) return false;
  }
  return esp_wifi_set_csi(enabled)==ESP_OK;
}

void EspNowTransport::onCsi(void*,wifi_csi_info_t* info) {
  if(!info || !info->buf || info->len<8) return;
  auto& self=instance(); uint8_t head=self.csiHead_.load(std::memory_order_relaxed);
  if(uint8_t(head-self.csiTail_.load(std::memory_order_acquire))>=4) { ++self.csiDropped_; return; }
  auto& sample=self.csi_[head%4]; memcpy(sample.mac,info->mac,6); sample.tick=millis();
  uint16_t skip=info->first_word_invalid?4:0;
  sample.size=info->len-skip>128?128:info->len-skip;
  memcpy(sample.data,info->buf+skip,sample.size);
  self.csiHead_.store(uint8_t(head+1),std::memory_order_release);
}

bool EspNowTransport::receiveCsi(CsiSample& sample) {
  uint8_t tail=csiTail_.load(std::memory_order_relaxed);
  if(tail==csiHead_.load(std::memory_order_acquire)) return false;
  sample=csi_[tail%4]; csiTail_.store(uint8_t(tail+1),std::memory_order_release); return true;
}
}
