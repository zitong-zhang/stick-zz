#pragma once
#include <cstdint>
namespace textpress {
enum class Event { none, hold, release, tap };

// 一个按键分短按和长按，与硬件无关。
// 按住满 hold_ms 才算长按：那一刻报一次 hold，松开时报 release。
// 没按够就松开算短按，报 tap
struct Press {
    bool down = false;
    bool holding = false;        // 已经按够时间了
    uint32_t since_ms = 0;       // 按下的时刻

    void press(uint32_t now_ms) {
        down = true;
        holding = false;
        since_ms = now_ms;
    }

    // 每帧问一次。两个无符号数相减，millis() 回绕的时候也算得对
    Event tick(uint32_t now_ms, uint32_t hold_ms) {
        if (!down || holding || now_ms - since_ms < hold_ms) return Event::none;
        holding = true;
        return Event::hold;
    }

    Event release() {
        if (!down) return Event::none;
        down = false;
        if (holding) {
            holding = false;
            return Event::release;
        }
        return Event::tap;
    }
};
}
