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
    return connected() ? "connected" : "ready";
  }

  bool ready() const { return enabled_ && measurement_; }
  bool connected() const { return ready() && connection_.load() != Disconnected; }

  void tick(uint32_t now, bool available, const CrankStream& crank, const Ride& ride,
            const Settings& settings, float rpm) {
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
    uint8_t csc[CrankStream::Bytes];
    crank.encode(csc);
    measurement_->setValue(csc, sizeof(csc));
    measurement_->notify();

    uint8_t ftms[IndoorBikeData::Bytes];
    if (IndoorBikeData::encode(ftms, ride, settings, rpm)) {
      indoorBike_->setValue(ftms, sizeof(ftms));
      indoorBike_->notify();
    }
  }

private:
  static constexpr uint16_t Disconnected = UINT16_MAX;
  static constexpr const char* Name = "Circle Bike";
  BLEServer* server_ = nullptr;
  BLECharacteristic* measurement_ = nullptr;
  BLECharacteristic* indoorBike_ = nullptr;
  BLE2902* crankSubscription_ = nullptr;
  BLE2902* bikeSubscription_ = nullptr;
  std::atomic<uint32_t> connection_{Disconnected};
  std::atomic<bool> linkChanged_{false};
  bool enabled_ = false, advertising_ = false;
  uint16_t closing_ = Disconnected;
  uint32_t lastReport_ = 0;

  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    // The pinned Arduino library keeps descriptor values across connections.
    crankSubscription_->setNotifications(false);
    bikeSubscription_->setNotifications(false);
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
    beginCadence();
    beginFitnessMachine();
    server_->setCallbacks(this);

    BLEAdvertisementData advertisement, scanResponse;
    advertisement.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
    uint8_t services[]{5, 0x03, 0, 0, 0, 0}; // Complete list of two 16-bit UUIDs.
    write16(services + 2, CscService);
    write16(services + 4, FtmsService);
    advertisement.addData(std::string(reinterpret_cast<const char*>(services), sizeof(services)));
    uint8_t machine[]{1, 0, 0}; // Available flag followed by the machine type.
    write16(machine + 1, FtmsIndoorBikeType);
    advertisement.setServiceData(BLEUUID(FtmsService),
                                 std::string(reinterpret_cast<const char*>(machine), sizeof(machine)));
    advertisement.setName(Name);
    scanResponse.setAppearance(CadenceAppearance);
    auto* advertising = BLEDevice::getAdvertising();
    advertising->setAdvertisementData(advertisement);
    advertising->setScanResponseData(scanResponse);
    advertising->setScanResponse(true);
  }

  void beginCadence() {
    auto* service = server_->createService(BLEUUID(CscService));
    auto* feature = service->createCharacteristic(BLEUUID(CscFeature), BLECharacteristic::PROPERTY_READ);
    uint16_t mask = CrankSupported;
    feature->setValue(mask);
    measurement_ = service->createCharacteristic(BLEUUID(CscMeasurement), BLECharacteristic::PROPERTY_NOTIFY);
    crankSubscription_ = new BLE2902();
    measurement_->addDescriptor(crankSubscription_);
    service->start();
  }

  void beginFitnessMachine() {
    auto* service = server_->createService(BLEUUID(FtmsService));
    auto* feature = service->createCharacteristic(BLEUUID(FtmsFeature), BLECharacteristic::PROPERTY_READ);
    uint8_t bytes[IndoorBikeData::FeatureBytes];
    IndoorBikeData::features(bytes);
    feature->setValue(bytes, sizeof(bytes));
    indoorBike_ = service->createCharacteristic(BLEUUID(FtmsIndoorBikeData), BLECharacteristic::PROPERTY_NOTIFY);
    bikeSubscription_ = new BLE2902();
    indoorBike_->addDescriptor(bikeSubscription_);
    service->start();
  }
};
}} // namespace circle::bike
