#include <M5Unified.h>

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
}

void loop() {
  M5.update();
  if (M5.BtnA.wasPressed()) Serial.println("KEY1 down");
  if (M5.BtnA.wasReleased()) Serial.println("KEY1 up");
  if (M5.BtnB.wasPressed()) Serial.println("KEY2 down");
  delay(10);
}
