#pragma once
// 把沙子画到屏幕上。网格 120×67，每格 2×2 像素。
//
// 整块屏幕先画在一块内存画布上，再整块推到屏幕，不闪。像素直接写进画布（一格 4 个数），每帧只写变了的那几格，
// 再整块推一次（约 13 毫秒）。只推变了的那几行试过，反而慢两倍多：屏幕设了横屏旋转，图形库对不是整块的图像
// 只能一个像素一个像素地转着拷。以上都是 2026-12-01 在真机上量的。
//
// 画布建不出来（内存不够）的时候改成直接往屏幕上一格一格画。一样能用，只是变化的格子多的那几帧会慢
#include <M5GFX.h>

#include <cstdint>

#include "../core/sand.h"
#include "internal_alloc.h"

namespace sand_screen {

// 小程序用的那一屏沙：每一步都要取的数组放内部内存，每帧只顺着走一两遍的放 PSRAM
using SandField = sand::Field<InternalAlloc<void>, PsramAlloc<void>>;

constexpr int kCols = 120, kRows = 67;      // 每格 2×2 像素。屏幕高 135 像素，最下面 1 行用不到
constexpr int kCell = 2;

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>((r >> 3 << 11) | (g >> 2 << 5) | (b >> 3));
}
constexpr uint16_t kSandLight = rgb565(236, 200, 120);
constexpr uint16_t kSandDark = rgb565(205, 160, 85);

// 建画布。调用过之后再调用没有影响
void begin();

// 整屏重画，推到屏幕。进小程序的时候调
void drawAll(const SandField& sand);

// 把上次之后变了的格子改到画布上，再推到屏幕。没有变化就什么都不做。每帧调一次
void drawChanges(SandField& sand);

// 上一次 drawAll、drawChanges 往屏幕上推用了多少微秒。没推就是 0
uint32_t pushMicros();

}  // namespace sand_screen
