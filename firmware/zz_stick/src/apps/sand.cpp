// 沙子：屏幕上铺一层沙。倾斜设备，沙子朝低处流；颠倒过来，整层沙散开落下去；晃一晃就散开。
//
// 物理在 core/sand.h：每粒沙有自己的位置和速度，飞在空中的沙谁也不挡，停下来的沙按休止角来滑。
// 网格 120×67，每格 2×2 像素。这里每 30 毫秒一帧，一帧里物理走 3 步、重画一次。
// 每一步只看在空中的沙和“旁边刚变过”的停着的沙，所以正在飞的沙越多越忙，都停稳了一步都不走。
// 真机上量过（2026-12-03，飞着的沙一步挪 2 格）：落下的时候物理一帧 11 毫秒，颠倒、转向 20 毫秒，
// 最忙的一帧 34 到 45 毫秒；画屏幕 16 毫秒（推屏就占 13 毫秒）。流动时每秒 19 帧上下（用户手里量的中位数）。
// 晃设备的时候物理平均 29 到 56 毫秒，最忙的一帧 0.12 秒（几千粒沙同时找空格子的那一帧，见 core/sand.h 的 land）。
// 1 格的时候落下 6 毫秒、颠倒转向 10 毫秒，流动时每秒 22 到 24 帧。用户嫌整层沙掉下来慢，在设备上试过
// 1 到 4 倍，挑了 2 倍（见 core/sand.h 开头的第 5 条）。
//
// 内存：沙子的数组要内部内存 64KB 上下（见 internal_alloc.h）。进了这个小程序才建，退出去就放掉，
// 下次进来重新铺一屏。不然切回 zz 对讲之后，它处理蓝牙消息的内存就被沙子占着
//
// 声音：一段能无缝循环的沙沙声（assets/sand_wav.h，tools/make_sand_sound.py 生成）在扬声器的第 7 路上循环放，
// 每帧按这一帧落地的沙粒数调这一路的音量（core/sand_sound.h），静下来半秒就停。在空中的沙不出声，落到底才响。
// 音色（细沙）和音量（最轻的一档，上限 90）是 2026-12-04 用户在设备上从九个组合里挑的。
// 加了声音每帧的耗时只多 4% 以内（12-03 真机上量过：同一个种子先不放声音跑一遍、再放着跑一遍）
//
// 怎么画在 sand_screen：整块屏幕先画在内存画布上，只把变了的格子写进去，再整块推到屏幕。
// 一帧走了 3 步，要报告的是“上次报告之后变了的格子”，不是“最后一步变了的格子”（见 core/sand.h 的 reportChanges）。
// 沙子停住、方向没变的时候一步都不走，也不推，不占 CPU
#include <M5Unified.h>

#include <algorithm>
#include <esp_system.h>
#include <stdio.h>

#include "app.h"
#include "internal_alloc.h"
#include "sand_screen.h"
#include "../assets/sand_wav.h"
#include "../core/sand.h"
#include "../core/sand_sound.h"

void sandSoundTick(uint32_t now, int landed);      // 定义在文件后面（主程序里的临时诊断也要调它）

namespace {

constexpr uint32_t kFrameMillis = 30;         // 每帧这么久
constexpr float kDensity = 0.35f;             // 开局铺多少沙

sand_screen::SandField g_sand(sand_screen::kCols, sand_screen::kRows);
sand::Tilt g_tilt;
uint32_t g_lastFrame = 0;
uint32_t g_secondAt = 0;          // 这一秒从什么时候算起
int g_frames = 0;                 // 这一秒画了几帧
uint32_t g_longestFrame = 0;      // 这一秒里最忙的一帧用了多少微秒
uint32_t g_longestPush = 0;       // 这一秒里往屏幕上推得最久的一次用了多少微秒
int g_longestAir = 0;             // 这一秒里在空中的沙最多有多少

constexpr uint8_t kSoundChannel = 7;         // 沙子的声音独占扬声器的一路。库一共 8 路（0 到 7）；
                                            // 自动挑通道的声音（提示音、木鱼声）从 7 往下找空路，会落到别的路上
sand::SoundLevel g_sound;
uint32_t g_prevTick = 0;         // 上一次走物理帧是什么时候：算这一帧有多久

unsigned long millisOf(uint32_t microsValue) { return microsValue / 1000; }

void enter() {
    g_sound.reset();                          // 声音从不出声开始；上一回的在退出的时候已经停了
    g_prevTick = 0;
    g_sand.scatter(esp_random(), kDensity);   // 每次进来都铺一屏新的
    g_tilt = sand::Tilt{};                    // 读数重新取：上一次读数离现在太久了，拿它比会以为设备被甩了一下
    sand_screen::begin();
    sand_screen::drawAll(g_sand);
    const uint32_t now = millis();
    g_lastFrame = now;
    g_secondAt = now;
    g_frames = 0;
    g_longestFrame = 0;
    g_longestPush = 0;
    g_longestAir = 0;
}

// 退出去：把沙子和它的数组全放掉，内部内存留给别的小程序；把声音这一路停掉
void exit() {
    M5.Speaker.stop(kSoundChannel);
    g_sand = sand_screen::SandField(sand_screen::kCols, sand_screen::kRows);
    Serial.printf("sand: released free=%u\n", ESP.getFreeHeap());
}

void tick(uint32_t now) {
    // 每秒往串口打一行：画了几帧，最忙的一帧用了多久，其中推到屏幕最久一次用了多久，在空中的沙最多几粒
    if (now - g_secondAt >= 1000) {
        Serial.printf("sand fps=%d longest=%lums push=%lums air=%d\n", g_frames, millisOf(g_longestFrame),
                      millisOf(g_longestPush), g_longestAir);
        g_secondAt = now;
        g_frames = 0;
        g_longestFrame = 0;
        g_longestPush = 0;
        g_longestAir = 0;
    }
    if (now - g_lastFrame < kFrameMillis) return;
    g_lastFrame = now;
    const uint32_t started = micros();
    float ax = 0, ay = 0, az = 0;
    bool stepped = false;
    if (M5.Imu.getAccelData(&ax, &ay, &az)) {
        g_tilt.update(ax, ay);
        g_sand.frame(g_tilt.gx, g_tilt.gy, g_tilt.kick);
        stepped = true;
    }
    sand_screen::drawChanges(g_sand);
    // 没走物理的那一帧按「没有沙落地」算，声音才会淡下去
    sandSoundTick(now, stepped ? g_sand.landedCount : 0);
    ++g_frames;
    g_longestFrame = std::max(g_longestFrame, micros() - started);
    g_longestPush = std::max(g_longestPush, sand_screen::pushMicros());
    g_longestAir = std::max(g_longestAir, g_sand.flyingCount);
}

}  // namespace

// 这一路的音量跟着这一帧落地的沙粒数走；该放就开始放，该停就停。每帧调一次。
// 不放在匿名名字空间里：主程序里的临时诊断要调它，和小程序走同一条路
void sandSoundTick(uint32_t now, int landed) {
    const float frameMs = g_prevTick ? static_cast<float>(now - g_prevTick) : 30.0f;
    g_prevTick = now;
    const bool wasPlaying = g_sound.playing();
    const uint8_t volume = g_sound.update(landed, frameMs);
    if (g_sound.playing()) {
        M5.Speaker.setChannelVolume(kSoundChannel, volume);
        if (!wasPlaying) M5.Speaker.playWav(kSandWav, kSandWavLen, 0, kSoundChannel);   // 重复次数给 0：一直循环
    } else if (wasPlaying) {
        M5.Speaker.stop(kSoundChannel);        // 静了一阵了，把这一路停掉，后台不用再白 mix 一路静音
    }
}

static_assert(std::is_move_assignable<sand_screen::SandField>::value, "退出去的时候要把它整个换成一个新的");
App sandApp = {"sand", "沙子", enter, exit, tick, nullptr, nullptr, nullptr};
