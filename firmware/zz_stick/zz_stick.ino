#include <M5Unified.h>
#include "src/assets/font_cn_12.h"
#include "src/core/bitmap_text.h"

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
}

void loop() {
  M5.update();
  if (M5.BtnA.wasPressed()) Serial.println("KEY1 down");
  if (M5.BtnA.wasReleased()) Serial.println("KEY1 up");
  if (M5.BtnB.wasPressed()) Serial.println("KEY2 down");
  delay(10);
}
