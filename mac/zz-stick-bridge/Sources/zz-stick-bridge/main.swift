import CoreBluetooth
import Foundation
import ZZStickCore

// 设备 zz-stick 上的服务和两个特征。UUID 和固件 ble_link.cpp 里的一致
let serviceID = CBUUID(string: "ba5c8c1d-f574-470e-a459-ab22e22fda21")
let txID = CBUUID(string: "7c97314a-21f3-4aca-8652-c92ac7824df1")      // 设备到 Mac，通知
let rxID = CBUUID(string: "b69a9f9c-8d94-4302-8920-277a23f67379")      // Mac 到设备，写入

let usage = """
用法: zz-stick-bridge --selftest
      zz-stick-bridge --listen
      zz-stick-bridge --send '<一条 JSON>'
"""

func log(_ text: String) {
    print("\(Date().formatted(date: .omitted, time: .standard))  \(text)")
    fflush(stdout)
}

func stateName(_ state: CBManagerState) -> String {
    switch state {
    case .poweredOn: return "已打开"
    case .poweredOff: return "关着"
    case .unauthorized: return "没有权限（系统设置 → 隐私与安全性 → 蓝牙）"
    case .unsupported: return "这台 Mac 不支持蓝牙"
    case .resetting: return "正在重置"
    default: return "状态未知"
    }
}

/// 找到 zz-stick，连上，订阅它的通知。断开了就重新找
final class Central: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    private var manager: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var tx: CBCharacteristic?
    private var rx: CBCharacteristic?
    private var framer = LineFramer()

    /// 连上并且订阅成功之后调用。每次重新连上都再调一次
    var onReady: (() -> Void)?

    override init() {
        super.init()
        // 一创建就会触发系统的蓝牙授权；--selftest 用不到蓝牙，不会走到这里
        manager = CBCentralManager(delegate: self, queue: nil)
    }

    func send(_ line: String) {
        guard let peripheral, let rx else {
            log("还没连上设备，这一条没发：\(line)")
            return
        }
        // 一个蓝牙包装不下就按能写的最大长度切片；设备那头按换行符重组
        let size = peripheral.maximumWriteValueLength(for: .withoutResponse)
        for part in chunks(line, size) {
            peripheral.writeValue(part, for: rx, type: .withoutResponse)
        }
        log("已发送 \(line)")
    }

    private func resumeScan() {
        tx = nil
        rx = nil
        peripheral = nil
        if manager.state == .poweredOn {
            log("开始找 zz-stick")
            manager.scanForPeripherals(withServices: [serviceID])
        }
    }

    // MARK: - CBCentralManagerDelegate

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        log("蓝牙：\(stateName(central.state))")
        switch central.state {
        case .poweredOn:
            resumeScan()
        case .unauthorized, .unsupported:
            exit(1)                                  // 这两种等不出结果，直接退出
        default:
            break                                    // 关着、重置中：等着，打开后会再收到通知
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        let name = advertisementData[CBAdvertisementDataLocalNameKey] as? String ?? peripheral.name ?? "(没报名字)"
        log("找到了 \(name)，信号 \(RSSI) dBm")
        central.stopScan()
        self.peripheral = peripheral
        central.connect(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        log("已连接")
        peripheral.delegate = self
        peripheral.discoverServices([serviceID])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        log("连接失败\(error.map { "：\($0)" } ?? "")")
        resumeScan()
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        log("断开了\(error.map { "：\($0.localizedDescription)" } ?? "")")
        resumeScan()
    }

    // MARK: - CBPeripheralDelegate

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        for service in peripheral.services ?? [] where service.uuid == serviceID {
            peripheral.discoverCharacteristics([txID, rxID], for: service)
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        for characteristic in service.characteristics ?? [] {
            if characteristic.uuid == txID { tx = characteristic }
            if characteristic.uuid == rxID { rx = characteristic }
        }
        guard let tx else {
            log("设备上没找到发通知的那个特征")
            return
        }
        peripheral.setNotifyValue(true, for: tx)
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard characteristic.uuid == txID else { return }
        if let error {
            log("订阅失败：\(error.localizedDescription)")
            return
        }
        if characteristic.isNotifying {
            log("已订阅，设备就绪")
            onReady?()
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard characteristic.uuid == txID, error == nil, let data = characteristic.value else { return }
        for line in framer.feed(data) {
            log("收到 \(line)  →  \(decode(line))")
        }
    }
}

// MARK: - 入口

var arguments = Array(CommandLine.arguments.dropFirst())
if arguments.first == "--selftest" {                 // 只测协议层，不碰蓝牙
    exit(runSelfTest() ? 0 : 1)
}
guard arguments.first == "--listen" || arguments.first == "--send", arguments.count <= 2 else {
    print(arguments.isEmpty ? usage : "参数不对\n\n\(usage)")
    exit(2)
}
let toSend = arguments.first == "--send" ? arguments.dropFirst().first : nil
if arguments.first == "--send", toSend == nil {
    print("--send 后面要跟一条 JSON\n\n\(usage)")
    exit(2)
}

let central = Central()
var sent = false
central.onReady = {
    guard let toSend else { return }
    if !sent {
        sent = true
        central.send(toSend)
        DispatchQueue.main.asyncAfter(deadline: .now() + 10) { exit(0) }   // 发完再听 10 秒
    }
}
if toSend != nil {                                    // 发送模式下，30 秒内设备没就绪就算失败
    DispatchQueue.main.asyncAfter(deadline: .now() + 30) {
        log("30 秒内没连上设备")
        exit(1)
    }
}
log("等设备…（Ctrl-C 结束）")
RunLoop.main.run()
