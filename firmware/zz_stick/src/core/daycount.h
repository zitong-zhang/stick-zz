#pragma once
#include <cstdint>
#include <string>

namespace daycount {

// 敲击的计数：总计，和今天的。今天是哪一天由 Mac 告诉（桥每分钟发一次 time），设备自己没有时钟
struct Counter {
    int total = 0;
    int today = 0;
    std::string date;              // 现在认的日期，形如 2026-12-01。还不知道是哪天的时候是空的

    void setToday(const std::string& d) {
        if (d.empty() || d == date) return;    // 空的日期不理；同一天不动
        if (!date.empty()) today = 0;          // 换了日子，今天的从头数。
                                              // 还不知道日期的时候敲的那几下，等日期来了就算那一天的，不清
        date = d;
    }

    void bump() { ++total; ++today; }
};

// 往 Flash 里写的节流。敲一下写一次的话，敲得勤了白白费擦写次数。
// 有变化之后等这么久、期间没再变，才到写的时候
struct SaveThrottle {
    static constexpr uint32_t kWaitMs = 2000;

    void changed(uint32_t now_ms) { changedAt = now_ms; pending_ = true; }
    bool pending() const { return pending_; }
    // 两个无符号数相减，millis() 回绕的时候也算得对
    bool timeToSave(uint32_t now_ms) const { return pending_ && now_ms - changedAt >= kWaitMs; }
    void saved() { pending_ = false; }

private:
    uint32_t changedAt = 0;
    bool pending_ = false;
};

}  // namespace daycount
