import CoreBluetooth
import Foundation

final class Probe: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private let cadenceService = CBUUID(string: "1816")
    private let bikeService = CBUUID(string: "1826")
    private let crank = CBUUID(string: "2A5B")
    private let indoor = CBUUID(string: "2AD2")
    private let expectedFeatures: [CBUUID: Data] = [
        CBUUID(string: "2A5C"): Data([2, 0]),
        CBUUID(string: "2ACC"): Data([6, 16, 0, 0, 0, 0, 0, 0]),
    ]
    private let expectedMachine = Data([1, 32, 0])
    private lazy var central = CBCentralManager(delegate: self, queue: nil)
    private var candidates: [UUID: CBPeripheral] = [:]
    private var selected: CBPeripheral?
    private var services: [CBService] = []
    private var characteristics: [CBUUID: CBCharacteristic] = [:]
    private var subscriptions: [CBUUID] = []
    private var features: Set<CBUUID> = []
    private var samples: [String: [String]] = [:]
    private var finished = false
    private var phase = "scanning"

    func run(seconds: Double) {
        _ = central
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { [self] in
            guard !finished else { return }
            if selected == nil {
                fail("Circle Bike was not found with both Bluetooth services. Enable Bluetooth on Circle and disconnect other collectors.")
            } else {
                fail("Bluetooth check timed out while \(phase). Features: \(features.map(\.uuidString).sorted()). Notifications: \(samples.keys.sorted()).")
            }
        }
        RunLoop.main.run()
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            central.scanForPeripherals(withServices: [cadenceService, bikeService])
        case .poweredOff:
            fail("Enable Bluetooth on this Mac.")
        case .unauthorized:
            fail("Allow Bluetooth access for Circle or its host in macOS Privacy & Security.")
        case .unsupported:
            fail("This Mac does not support Bluetooth LE.")
        default:
            break
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi: NSNumber) {
        guard advertisementData[CBAdvertisementDataLocalNameKey] as? String == "Circle Bike",
              let services = advertisementData[CBAdvertisementDataServiceUUIDsKey] as? [CBUUID],
              services.contains(cadenceService), services.contains(bikeService),
              let serviceData = advertisementData[CBAdvertisementDataServiceDataKey] as? [CBUUID: Data],
              serviceData[bikeService] == expectedMachine else { return }
        candidates[peripheral.identifier] = peripheral
        guard candidates.count == 1, selected == nil else { return }
        DispatchQueue.main.asyncAfter(deadline: .now() + 1) { [self] in
            guard !finished, selected == nil else { return }
            guard candidates.count == 1, let device = candidates.values.first else {
                return fail("Multiple Circle Bike peripherals are advertising. Enable Bluetooth only on the unit under test.")
            }
            central.stopScan()
            selected = device
            phase = "connecting"
            central.connect(device)
        }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        peripheral.delegate = self
        phase = "discovering services"
        peripheral.discoverServices([cadenceService, bikeService])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        fail(error?.localizedDescription ?? "Could not connect to Circle Bike.")
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        if !finished { fail(error?.localizedDescription ?? "Circle Bike disconnected during the check.") }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard error == nil, let services = peripheral.services, services.count == 2 else {
            return fail("Circle Bike did not expose both fitness services.")
        }
        self.services = services
        discoverNext(on: peripheral)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard error == nil, let characteristics = service.characteristics else {
            return fail("Could not discover characteristics on \(service.uuid).")
        }
        for characteristic in characteristics {
            self.characteristics[characteristic.uuid] = characteristic
        }
        discoverNext(on: peripheral)
    }

    private func discoverNext(on peripheral: CBPeripheral) {
        if let service = services.popLast() {
            phase = "discovering characteristics for \(service.uuid)"
            peripheral.discoverCharacteristics(nil, for: service)
        } else {
            let required = Array(expectedFeatures.keys) + [crank, indoor]
            guard required.allSatisfy({ characteristics[$0] != nil }) else {
                return fail("Circle Bike is missing a required characteristic.")
            }
            subscriptions = [indoor, crank]
            readNext(on: peripheral)
        }
    }

    private func readNext(on peripheral: CBPeripheral) {
        if let feature = expectedFeatures.keys.first(where: { !features.contains($0) }) {
            phase = "reading \(feature)"
            peripheral.readValue(for: characteristics[feature]!)
        } else {
            subscribeNext(on: peripheral)
        }
    }

    private func subscribeNext(on peripheral: CBPeripheral) {
        if let id = subscriptions.popLast() {
            phase = "subscribing to \(id)"
            peripheral.setNotifyValue(true, for: characteristics[id]!)
        } else {
            phase = "receiving measurements"
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic,
                    error: Error?) {
        guard error == nil, characteristic.isNotifying else {
            return fail("Subscription failed for \(characteristic.uuid): \(error?.localizedDescription ?? "disabled")")
        }
        subscribeNext(on: peripheral)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard !finished else { return }
        let id = characteristic.uuid
        guard error == nil, let data = characteristic.value else { return fail("Could not receive \(id).") }
        if let expected = expectedFeatures[id] {
            guard data == expected else { return fail("Unexpected feature value for \(id).") }
            features.insert(id)
            readNext(on: peripheral)
        } else {
            let header = id == crank ? Data([2]) : Data([0x14, 0x08])
            guard data.count == (id == crank ? 5 : 11), data.starts(with: header) else {
                return fail("Unexpected measurement format for \(id).")
            }
            if samples[id.uuidString, default: []].count < 2 {
                samples[id.uuidString, default: []].append(data.map { String(format: "%02x", $0) }.joined())
            }
        }
        guard features.count == 2, samples[crank.uuidString]?.count == 2, samples[indoor.uuidString]?.count == 2 else { return }
        finished = true
        let result: [String: Any] = [
            "status": "passed", "peripheral": peripheral.identifier.uuidString,
            "features": features.map(\.uuidString).sorted(), "notifications_hex": samples,
        ]
        guard let json = try? JSONSerialization.data(withJSONObject: result),
              let output = String(data: json, encoding: .utf8) else { return fail("Could not encode the Bluetooth result.") }
        print(output)
        central.cancelPeripheralConnection(peripheral)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { exit(0) }
    }

    private func fail(_ message: String) {
        finished = true
        if let device = selected { central.cancelPeripheralConnection(device) }
        FileHandle.standardError.write(Data((message + "\n").utf8))
        exit(1)
    }
}

Probe().run(seconds: Double(CommandLine.arguments[1]) ?? 15)
