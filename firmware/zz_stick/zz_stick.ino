#include <M5Unified.h>
#include <ArduinoJson.h>
#include "src/apps/app.h"
#include "src/ble_link.h"
#include "src/ui.h"

// 小程序注册表，按 K2 切换的顺序排。开机进第一个
App* const kApps[] = {&zzTalk, &muyuApp, &sandApp};
const int kAppCount = sizeof(kApps) / sizeof(kApps[0]);

const uint8_t kVolume = 190;           // 木鱼声的音量。电池供电时不要超过 75%（约 191），再大会重启
const uint8_t kBeepVolume = 96;        // 开机提示音的音量。提示音是 1200Hz 的纯音，小喇叭对它很敏感，不用这么响
constexpr uint32_t kNameMillis = 800;  // 切换小程序时，名字显示多久

int g_current = 0;                     // 当前是第几个小程序
std::string g_today;                   // Mac 最近一次告诉的日期。声明在 app.h
bool g_showingName = true;             // 名字还在屏幕上，小程序还没进入
uint32_t g_nameUntil = 0;

// 清屏，把小程序的名字放大一倍放在正中
void showName() {
  const App* app = kApps[g_current];
  M5.Display.fillScreen(TFT_BLACK);
  ui::text(app->name, (ui::kWidth - ui::textWidth(app->name, 2)) / 2,
           (ui::kHeight - ui::kGlyphHeight * 2) / 2, TFT_WHITE, 2);
  g_showingName = true;
  g_nameUntil = millis() + kNameMillis;
  Serial.printf("APP %s\n", app->id);
  sendMessage("app", app->id);   // 告诉 Mac 现在是哪个小程序。没连上时发不出去，连上的那一刻会再发一次
}

// K2：切到下一个小程序
void switchToNext() {
  if (kApps[g_current]->onExit) kApps[g_current]->onExit();
  g_current = (g_current + 1) % kAppCount;
  showName();
}

// 收到 Mac 的一行：拆成 JSON 交给当前小程序。小程序不关心的类型在这里处理
void onBleLine(std::string line) {
  JsonDocument doc;
  if (deserializeJson(doc, line) != DeserializationError::Ok) return;   // 不是 JSON 的行丢掉
  JsonObject obj = doc.as<JsonObject>();
  // 长消息只打类型和长度。一条消息几百字节的全打出来，既刷屏，又容易在主机读取停顿时丢掉后半截
  // （见计划「工作方式」里关于串口日志的那一条）
  if (line.size() <= 120) {
    Serial.printf("recv %s\n", line.c_str());
  } else {
    Serial.printf("recv %s（%d 字节）\n", obj["t"] | "", static_cast<int>(line.size()));
  }
  if (strcmp(obj["t"] | "", "ping") == 0) sendMessage("pong");
  // 桥每分钟发一次 time，带着日期。记下来给要用日期的小程序（电子木鱼），不管它那时在不在前台
  if (strcmp(obj["t"] | "", "time") == 0) {
    const char* date = obj["date"] | "";
    if (*date) g_today = date;
  }
  if (kApps[g_current]->onMessage) kApps[g_current]->onMessage(obj);
}

void onBleConn(bool is_connected) {
  Serial.printf("BLE %s\n", is_connected ? "connected" : "disconnected");
  if (is_connected) sendMessage("app", kApps[g_current]->id);   // 刚连上，告诉 Mac 现在是哪个小程序
  // 蓝牙的连接状态不是 Mac 发来的消息，小程序却需要知道它（屏幕上要显示“未连接”），
  // 所以在这里自己拼一条内部的，交给当前小程序。类型名用 link，Mac 不会发这种类型
  JsonDocument doc;
  doc["t"] = "link";
  doc["v"] = is_connected ? "connected" : "disconnected";
  if (kApps[g_current]->onMessage) kApps[g_current]->onMessage(doc.as<JsonObject>());
}

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = true;
  M5.begin(cfg);
  M5.Display.setRotation(1);          // 横屏 240x135
  Serial.println("BOOT ok");

  M5.Speaker.begin();
  M5.Speaker.setVolume(kVolume);

  ble_link::begin("zz-stick", onBleLine, onBleConn);
  Serial.println("BLE advertising");

  showName();                         // 开机进第一个小程序
}

void loop() {
  M5.update();

  // 开机提示音。扬声器（ES8311）刚上电时还出不了声，紧跟着 begin() 播是听不到的，所以等 1 秒再响。
  // 响度不用跟着木鱼声走：先把主音量调过去，等它播完再调回来
  static bool greeted = false;
  if (!greeted && millis() >= 1000) {
    greeted = true;
    M5.Speaker.setVolume(kBeepVolume);
    M5.Speaker.tone(1200, 60);
    delay(120);
    M5.Speaker.setVolume(kVolume);
    Serial.println("BEEP");
  }

  ble_link::loop();                   // 收到的消息、连接状态，都是在这里转给上面的两个回调的

  if (g_showingName) {                // 名字还没显示够时间。这期间的按键不交给小程序，免得它还没进入就被操作
    if (millis() >= g_nameUntil) {
      g_showingName = false;
      if (kApps[g_current]->onEnter) kApps[g_current]->onEnter();
    }
  } else {
    App* app = kApps[g_current];
    if (app->onLoop) app->onLoop(millis());
    if (M5.BtnA.wasPressed() && app->onKey1) app->onKey1(true);
    if (M5.BtnA.wasReleased() && app->onKey1) app->onKey1(false);
    // K2 切换下一个小程序。小程序说自己正忙的时候（zz 对讲在录音）不切
    if (M5.BtnB.wasPressed() && !(app->isBusy && app->isBusy())) switchToNext();
  }
  delay(10);
}
