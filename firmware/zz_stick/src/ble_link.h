#pragma once
#include <functional>
#include <string>
namespace ble_link {
// on_line：收到 Mac 发来的一行。
// on_conn：参数为 true 表示可以收发了（连上了，并且对方已经订阅了通知），false 表示断开了。
// 这两个回调都在 loop() 里被调用，也就是在主循环里
void begin(const char* device_name, std::function<void(std::string line)> on_line,
           std::function<void(bool connected)> on_conn);
bool connected();
void sendLine(const std::string& line);   // 自动分片；还没连上或者对方没订阅时，什么也不发
void loop();                              // 在 Arduino 的 loop() 里调用
}
