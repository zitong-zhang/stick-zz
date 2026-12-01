// 蓝牙通道：一个服务、两个特征。Mac 到设备是写入，设备到 Mac 是通知。
// 两边都是一行一条 JSON，以换行符结尾；一个蓝牙包装不下时按包长切片，收到的一方按换行符重组。
// 蓝牙协议栈在它自己的任务里回调。这里把回调里拿到的东西存起来，交给 loop() 在主循环里转给上层，
// 这样上层的回调里可以放心地画屏幕。
#include "ble_link.h"

#include <NimBLEDevice.h>

#include <deque>
#include <mutex>
#include <utility>

#include "core/lineframer.h"

namespace {

constexpr const char* kServiceUuid = "ba5c8c1d-f574-470e-a459-ab22e22fda21";
constexpr const char* kTxUuid = "7c97314a-21f3-4aca-8652-c92ac7824df1";   // 设备到 Mac，通知
constexpr const char* kRxUuid = "b69a9f9c-8d94-4302-8920-277a23f67379";   // Mac 到设备，写入
constexpr const char* kFwVersion = "0.1.0";
constexpr uint16_t kMtu = 517;               // 向对方请求的 MTU。实际能用到多少，以协商结果为准
constexpr size_t kMaxQueuedLines = 16;       // 上层来不及处理时，最多先存这么多行

std::function<void(std::string)> g_onLine;
std::function<void(bool)> g_onConn;
NimBLEServer* g_server = nullptr;
NimBLECharacteristic* g_tx = nullptr;
lineframer::LineFramer g_framer;             // 只在协议栈的任务里用

// 下面四样：协议栈的任务里写，主循环里读，所以用锁保护
std::mutex g_mutex;
std::deque<std::string> g_lines;
bool g_subscribed = false;                   // 对方订阅了通知，通知才送得到。没订阅之前发出去的都会丢
uint16_t g_mtu = 23;                         // 和对方协商出来的值。没连接时按协议规定的最小值算

bool g_reported = false;                     // 上一次告诉上层的连接状态，只在主循环里用

// 对上层来说的“已连接”：连上了，并且对方已经订阅了通知，也就是这时候发出去的东西才送得到。
// 连上之后到订阅之前有一秒左右的空档，这段时间里发给对方的通知会丢
bool readyLocked() { return g_subscribed; }

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, NimBLEConnInfo& connInfo) override {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_mtu = connInfo.getMTU();
  }

  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_subscribed = false;
      g_mtu = 23;
    }
    NimBLEDevice::startAdvertising();       // 断开后重新广播
  }

  void onMTUChange(uint16_t mtu, NimBLEConnInfo&) override {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_mtu = mtu;
  }
};

class TxCallbacks : public NimBLECharacteristicCallbacks {
  // 问候消息留到对方订阅之后再发：刚连上就发的话，那边还没订阅，这一行会丢
  void onSubscribe(NimBLECharacteristic*, NimBLEConnInfo& connInfo, uint16_t subValue) override {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      g_subscribed = subValue != 0;
      g_mtu = connInfo.getMTU();
    }
    if (subValue != 0) {
      ble_link::sendLine(std::string("{\"t\":\"hello\",\"fw\":\"") + kFwVersion + "\"}");
    }
  }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo&) override {
    std::string value = characteristic->getValue();
    for (auto& line : g_framer.feed(reinterpret_cast<const uint8_t*>(value.data()), value.size())) {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_lines.size() < kMaxQueuedLines) g_lines.push_back(std::move(line));
    }
  }
};

ServerCallbacks g_serverCallbacks;
TxCallbacks g_txCallbacks;
RxCallbacks g_rxCallbacks;

}  // namespace

namespace ble_link {

void begin(const char* device_name, std::function<void(std::string)> on_line,
           std::function<void(bool)> on_conn) {
  g_onLine = std::move(on_line);
  g_onConn = std::move(on_conn);
  NimBLEDevice::init(device_name);
  NimBLEDevice::setMTU(kMtu);
  g_server = NimBLEDevice::createServer();
  g_server->setCallbacks(&g_serverCallbacks);
  NimBLEService* service = g_server->createService(kServiceUuid);
  g_tx = service->createCharacteristic(kTxUuid, NIMBLE_PROPERTY::NOTIFY);
  g_tx->setCallbacks(&g_txCallbacks);
  NimBLECharacteristic* rx = service->createCharacteristic(kRxUuid, NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE);
  rx->setCallbacks(&g_rxCallbacks);
  service->start();
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->addServiceUUID(kServiceUuid);
  advertising->setName(device_name);
  advertising->enableScanResponse(true);     // 名字靠扫描响应带出去
  advertising->setDiscoverableMode(BLE_GAP_DISC_MODE_GEN);
  advertising->start();
}

bool connected() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return readyLocked();
}

void sendLine(const std::string& line) {
  uint16_t mtu;
  bool subscribed;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    mtu = g_mtu;
    subscribed = g_subscribed;
  }
  if (!g_tx || !subscribed) return;
  size_t payload = mtu > 23 ? mtu - 3 : 20;  // 每片要扣掉通知自己的 3 个字节
  for (const auto& part : lineframer::chunks(line, payload)) {
    g_tx->notify(reinterpret_cast<const uint8_t*>(part.data()), part.size());
  }
}

void loop() {
  std::deque<std::string> lines;
  bool now;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    lines.swap(g_lines);
    now = readyLocked();
  }
  for (auto& line : lines) {
    if (g_onLine) g_onLine(line);
  }
  if (now != g_reported) {
    g_reported = now;
    if (g_onConn) g_onConn(now);
  }
}

}  // namespace ble_link
