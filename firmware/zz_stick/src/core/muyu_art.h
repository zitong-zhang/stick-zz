#pragma once
// 电子木鱼的画面：版面，以及木鱼和木槌怎么画。和硬件无关，主机上测试、预览时也用这一份
#include <cmath>
#include <cstdint>

namespace muyu_art {

// 版面（横屏 240×135）：左边一块画木鱼，右边两行计数
constexpr int kScreenWidth = 240;
constexpr int kScreenHeight = 135;
constexpr int kFishWidth = 124;                          // 木鱼这一块多宽
constexpr int kFishHeight = 135;
constexpr int kPanelX = kFishWidth + 4;                  // 计数从哪儿开始画
constexpr int kPanelWidth = kScreenWidth - kPanelX;
constexpr int kLabelY[2] = {26, 78};                     // “今日”“总计”在多高
constexpr int kNumberY[2] = {42, 94};                    // 数字在多高
constexpr int kNumberScale = 2;                          // 数字放大一倍，一个字 12×24

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
constexpr uint16_t kLabelColor = rgb(255, 255, 255);
constexpr uint16_t kTodayColor = rgb(255, 255, 0);
constexpr uint16_t kTotalColor = rgb(255, 255, 255);

constexpr uint16_t kWoodDark = rgb(120, 70, 34);         // 轮廓、底座的边、槌杆
constexpr uint16_t kWoodShade = rgb(172, 112, 58);       // 背光的那一面
constexpr uint16_t kWood = rgb(214, 150, 86);            // 受光的那一面
constexpr uint16_t kWoodLight = rgb(240, 196, 136);      // 高光
constexpr uint16_t kMouth = rgb(52, 28, 14);             // 木鱼身上那道口子

// 木槌：手那一头固定在右上角，敲下去的时候槌头绕着它转到鱼身上。
// 角度是槌杆指的方向：屏幕的 y 轴朝下，0 度指向右，90 度指向下
constexpr float kPi = 3.14159265f;
constexpr float kPivotX = 120;
constexpr float kPivotY = 2;
constexpr float kArmLength = 67;                         // 手那一头到槌头中心的距离
constexpr float kRestAngle = 160.0f * kPi / 180;         // 平时举着
constexpr float kStruckAngle = 126.5f * kPi / 180;       // 敲在鱼身上

// 在木鱼那一块的左上角画下木鱼和木槌。画布要有 fillEllipse、fillCircle 这两个成员
// （固件里传的是 LGFX_Sprite，主机上测试时传一个只会记账的）
template <typename Canvas>
void drawFish(Canvas& c, bool struck) {
    // 敲下去的时候身子压扁一点：矮 2 像素、中心下移 2 像素，底边不动
    const int cy = 84 + (struck ? 2 : 0);
    const int ry = 30 - (struck ? 2 : 0);
    // 底座
    c.fillEllipse(60, 117, 48, 9, kWoodDark);
    c.fillEllipse(60, 113, 48, 8, kWoodShade);
    // 身子：先是轮廓，再把背光的那一色铺满，最后把受光的那一面往上、往左错开 3 像素盖上去
    c.fillEllipse(60, cy, 44, ry + 2, kWoodDark);
    c.fillEllipse(60, cy, 42, ry, kWoodShade);
    c.fillEllipse(57, cy - 3, 39, ry - 3, kWood);
    c.fillEllipse(43, cy - 15, 10, 4, kWoodLight);
    // 那道口子
    c.fillEllipse(60, cy - 7, 18, 3, kMouth);
    // 木槌
    const float angle = struck ? kStruckAngle : kRestAngle;
    const float headX = kPivotX + kArmLength * std::cos(angle);
    const float headY = kPivotY + kArmLength * std::sin(angle);
    // 槌杆：沿着杆每隔一像素画一个半径 2 的小圆，首尾自然是圆的
    const int steps = static_cast<int>(kArmLength);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / steps;
        c.fillCircle(static_cast<int>(kPivotX + (headX - kPivotX) * t + 0.5f),
                     static_cast<int>(kPivotY + (headY - kPivotY) * t + 0.5f), 2, kWoodDark);
    }
    // 槌头：深色的边，浅色的心
    const int x = static_cast<int>(headX + 0.5f);
    const int y = static_cast<int>(headY + 0.5f);
    c.fillCircle(x, y, 9, kWoodDark);
    c.fillCircle(x - 1, y - 1, 7, kWood);
}

}  // namespace muyu_art
