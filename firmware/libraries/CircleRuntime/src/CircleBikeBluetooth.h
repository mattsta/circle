#pragma once
#include <BLE2902.h>
#include <BLEDevice.h>
#include <atomic>
#include <esp_bt_main.h>
#include <memory>
#include "CircleBikeBluetoothData.h"

namespace circle { namespace bike {
class Bluetooth : private BLEServerCallbacks {
public:
  void enable(bool enabled) {
    enabled_ = enabled;
    if (enabled && (!server_ || suspended_)) begin();
  }

  const char* state() const {
    if (!enabled_) return "off";
    if (!ready()) return "error";
    return connected() ? "connected" : "ready";
  }

  bool ready() const { return enabled_ && !suspended_ && cadence_.measurement && bike_.measurement; }
  bool connected() const { return ready() && connection_.load() != Disconnected; }

  bool suspend() {
    if (connection_.load() != Disconnected) return false;
    if (!BLEDevice::getInitialized()) return true;
    if (advertising_ && !stopAdvertising()) return false;
    if (connection_.load() != Disconnected) return false;
    BLEDevice::deinit(false);
    suspended_ = true;
    return esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_UNINITIALIZED &&
           esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE;
  }

  void resume() {
    if (suspended_ && enabled_) begin();
  }

  void tick(uint32_t now, bool available, const CrankStream& crank, const Ride& ride,
            const Settings& settings, float rpm) {
    if (!cadence_.measurement || suspended_) return;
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
    cadence_.measurement->setValue(csc, sizeof(csc));
    cadence_.measurement->notify();

    uint8_t ftms[IndoorBikeData::Bytes];
    if (IndoorBikeData::encode(ftms, ride, settings, rpm)) {
      bike_.measurement->setValue(ftms, sizeof(ftms));
      bike_.measurement->notify();
    }
  }

private:
  static constexpr uint16_t Disconnected = UINT16_MAX;
  static constexpr const char* Name = "Circle Bike";
  // The pinned Arduino wrapper stores non-owning pointers in its service maps.
  struct Service {
    std::unique_ptr<BLEService> service;
    std::unique_ptr<BLECharacteristic> feature, measurement;
    std::unique_ptr<BLE2902> subscription;
  };
  std::unique_ptr<BLEServer> server_;
  Service cadence_, bike_;
  std::atomic<uint32_t> connection_{Disconnected};
  std::atomic<bool> linkChanged_{false};
  bool enabled_ = false, advertising_ = false, suspended_ = false;
  uint16_t closing_ = Disconnected;
  uint32_t lastReport_ = 0;

  static std::atomic<int>& stopStatus() {
    static std::atomic<int> status{-1};
    return status;
  }

  static void gapEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* data) {
    if (event == ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT) stopStatus().store(data->adv_stop_cmpl.status);
  }

  bool stopAdvertising() {
    stopStatus().store(-1);
    if (esp_ble_gap_stop_advertising() != ESP_OK) return false;
    const uint32_t started = millis();
    while (stopStatus().load() < 0 && uint32_t(millis() - started) < 100) delay(1);
    advertising_ = false;
    return stopStatus().load() == ESP_BT_STATUS_SUCCESS;
  }

  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    // The pinned Arduino library keeps descriptor values across connections.
    cadence_.subscription->setNotifications(false);
    bike_.subscription->setNotifications(false);
    connection_.store(event->connect.conn_id);
    linkChanged_.store(true);
  }

  void onDisconnect(BLEServer*, esp_ble_gatts_cb_param_t* event) override {
    uint32_t closed = event->disconnect.conn_id;
    if (connection_.compare_exchange_strong(closed, Disconnected)) linkChanged_.store(true);
  }

  void begin() {
    BLEDevice::init(Name);
    if (esp_bluedroid_get_status() != ESP_BLUEDROID_STATUS_ENABLED) return;
    server_.reset(BLEDevice::createServer());
    cadence_ = {};
    bike_ = {};
    beginCadence();
    beginFitnessMachine();
    server_->setCallbacks(this);
    BLEDevice::setCustomGapHandler(gapEvent);
    suspended_ = false;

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
    cadence_.service.reset(server_->createService(BLEUUID(CscService)));
    cadence_.feature.reset(cadence_.service->createCharacteristic(BLEUUID(CscFeature), BLECharacteristic::PROPERTY_READ));
    uint16_t mask = CrankSupported;
    cadence_.feature->setValue(mask);
    cadence_.measurement.reset(cadence_.service->createCharacteristic(BLEUUID(CscMeasurement), BLECharacteristic::PROPERTY_NOTIFY));
    cadence_.subscription.reset(new BLE2902());
    cadence_.measurement->addDescriptor(cadence_.subscription.get());
    cadence_.service->start();
  }

  void beginFitnessMachine() {
    bike_.service.reset(server_->createService(BLEUUID(FtmsService)));
    bike_.feature.reset(bike_.service->createCharacteristic(BLEUUID(FtmsFeature), BLECharacteristic::PROPERTY_READ));
    uint8_t bytes[IndoorBikeData::FeatureBytes];
    IndoorBikeData::features(bytes);
    bike_.feature->setValue(bytes, sizeof(bytes));
    bike_.measurement.reset(bike_.service->createCharacteristic(BLEUUID(FtmsIndoorBikeData), BLECharacteristic::PROPERTY_NOTIFY));
    bike_.subscription.reset(new BLE2902());
    bike_.measurement->addDescriptor(bike_.subscription.get());
    bike_.service->start();
  }
};
}} // namespace circle::bike
