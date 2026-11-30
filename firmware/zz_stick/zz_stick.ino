#include <M5Unified.h>
#include <ArduinoJson.h>
#include "src/assets/font_cn_12.h"
#include "src/assets/muyu_wav.h"
#include "src/ble_link.h"
#include "src/core/bitmap_text.h"

const uint8_t kVolume = 190;          // 木鱼声的音量。电池供电时不要超过 75%（约 191），再大会重启
const uint8_t kBeepVolume = 96;       // 开机提示音的音量。提示音是 1200Hz 的纯音，小喇叭对它很敏感，不用这么响

// 蓝牙：收到 Mac 发来的一行，打到串口，再原样包在 echo 里发回去。联调用，Task 8 会换成小程序
void onBleLine(std::string line) {
  Serial.printf("BLE recv: %s\n", line.c_str());
  JsonDocument echo;
  echo["t"] = "echo";
  JsonDocument received;
  if (deserializeJson(received, line) == DeserializationError::Ok) {
    echo["raw"].to<JsonVariant>().set(received.as<JsonVariantConst>());   // 是 JSON 就原样放进去
  } else {
    echo["raw"] = line;                                                    // 不是就当成一个字符串
  }
  std::string out;
  serializeJson(echo, out);
  ble_link::sendLine(out);
}

void onBleConn(bool is_connected) {
  Serial.printf("BLE %s\n", is_connected ? "connected" : "disconnected");
}

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = true;
  M5.begin(cfg);
  M5.Display.setRotation(1);          // 横屏 240x135
  M5.Display.setTextSize(2);
  M5.Display.setCursor(0, 0);
  M5.Display.println("zz-stick boot");
  Serial.println("BOOT ok");

  // 12 像素的点阵字，一行一行画在开机提示下面；最后一行正好 20 个汉字，用来看整行的宽度
  const char* lines[] = {
      "你好，管家。汇报项目",
      "zz-stick 0123456789 ABC xyz",
      "今天“收到”，明天——再说·12:30",
      "的一是在不了有和人这中大为上个国我以要他",
  };
  for (int i = 0; i < 4; ++i) {
    int end_x = bitmap_text::draw(lines[i], 0, 24 + i * 16, [](int x, int y, bool on) {
      M5.Display.drawPixel(x, y, on ? TFT_WHITE : TFT_BLACK);
    });
    Serial.printf("LINE %d ends at x=%d\n", i + 1, end_x);
  }

  M5.Speaker.begin();
  M5.Speaker.setVolume(kVolume);
  Serial.printf("IMU enabled=%d type=%d\n", M5.Imu.isEnabled(), (int)M5.Imu.getType());

  ble_link::begin("zz-stick", onBleLine, onBleConn);
  Serial.println("BLE advertising");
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

  if (M5.BtnA.wasPressed()) {
    Serial.println("KEY1 down");
    M5.Speaker.playWav(kMuyuWav, kMuyuWavLen);   // 不打断上一声，连按时一声叠一声
  }
  if (M5.BtnA.wasReleased()) Serial.println("KEY1 up");
  if (M5.BtnB.wasPressed()) Serial.println("KEY2 down");

  static uint32_t last_imu = 0;
  if (millis() - last_imu >= 500) {   // 每 500 毫秒打一次加速度读数（单位 g，静止时指向物理上方）
    last_imu = millis();
    float ax, ay, az;
    M5.Imu.getAccelData(&ax, &ay, &az);
    Serial.printf("IMU %.2f %.2f %.2f\n", ax, ay, az);
  }
  ble_link::loop();
  delay(10);
}
