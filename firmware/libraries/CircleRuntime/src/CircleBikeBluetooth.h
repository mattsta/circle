#pragma once
#include <BLE2902.h>
#include <BLEDevice.h>
#include <atomic>
#include "CircleBikeBluetoothData.h"

namespace circle { namespace bike {
class Bluetooth : private BLEServerCallbacks {
public:
  void enable(bool enabled) {
    enabled_ = enabled;
    if (enabled && !server_) begin();
  }

  const char* state() const {
    if (!enabled_) return "off";
    if (!measurement_) return "error";
    return connection_.load() == Disconnected ? "ready" : "connected";
  }

  void tick(uint32_t now, bool available, const CrankStream& crank) {
    if (!measurement_) return;
    if (linkChanged_.exchange(false)) advertising_ = false;
    const auto connection = connection_.load();
    if (!enabled_) {
      if (advertising_) {
        BLEDevice::stopAdvertising();
        advertising_ = false;
      }
      if (connection != Disconnected && connection != closing_) {
        closing_ = connection;
        server_->disconnect(connection);
      }
      return;
    }
    if (connection == Disconnected) {
      closing_ = Disconnected;
      if (!advertising_) {
        BLEDevice::startAdvertising();
        advertising_ = true;
      }
      return;
    }
    if (connection == closing_ || !available || uint32_t(now - lastReport_) < 1000) return;
    lastReport_ = now;
    uint8_t bytes[CrankStream::Bytes];
    crank.encode(bytes);
    measurement_->setValue(bytes, sizeof(bytes));
    measurement_->notify();
  }

private:
  static constexpr uint16_t Disconnected = UINT16_MAX;
  static constexpr const char* Name = "Circle Bike";
  BLEServer* server_ = nullptr;
  BLECharacteristic* measurement_ = nullptr;
  BLE2902* subscription_ = nullptr;
  std::atomic<uint32_t> connection_{Disconnected};
  std::atomic<bool> linkChanged_{false};
  bool enabled_ = false, advertising_ = false;
  uint16_t closing_ = Disconnected;
  uint32_t lastReport_ = 0;

  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    // The pinned Arduino library keeps descriptor values across connections.
    subscription_->setNotifications(false);
    connection_.store(event->connect.conn_id);
    linkChanged_.store(true);
  }

  void onDisconnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    uint32_t closed = event->disconnect.conn_id;
    if (connection_.compare_exchange_strong(closed, Disconnected)) linkChanged_.store(true);
  }

  void begin() {
    BLEDevice::init(Name);
    if (!BLEDevice::getInitialized()) return;
    server_ = BLEDevice::createServer();
    auto* service = server_->createService(BLEUUID(CscService));
    auto* feature = service->createCharacteristic(BLEUUID(CscFeature), BLECharacteristic::PROPERTY_READ);
    uint16_t mask = CrankSupported;
    feature->setValue(mask);
    measurement_ = service->createCharacteristic(BLEUUID(CscMeasurement), BLECharacteristic::PROPERTY_NOTIFY);
    subscription_ = new BLE2902();
    measurement_->addDescriptor(subscription_);
    service->start();
    server_->setCallbacks(this);

    BLEAdvertisementData advertisement;
    advertisement.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
    advertisement.setCompleteServices(BLEUUID(CscService));
    advertisement.setAppearance(CadenceAppearance);
    advertisement.setName(Name);
    BLEDevice::getAdvertising()->setAdvertisementData(advertisement);
    BLEDevice::getAdvertising()->setScanResponse(false);
  }
};
}} // namespace circle::bike
