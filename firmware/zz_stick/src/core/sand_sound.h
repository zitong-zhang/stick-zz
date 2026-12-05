#pragma once
#include <algorithm>
#include <cstdint>

// 沙子的声音该多响。跟着每一帧落地的沙粒数走：落地的越多越响；没有沙落地了就慢慢淡下去，
// 一点声音都没有了再把这一路关掉。只管算，不碰扬声器：放声音在 apps/sand.cpp。
// 设计在 docs/plans/2026-12-03-sand-sound-design.md
namespace sand {

struct SoundParams {
    int full = 400;         // 一帧里有这么多粒沙落地，就是最响。2026-12-03 在 Mac 上量的（2 倍速、2800 粒）：进小程序洒下来
                            //   一帧 80 到 430 粒（中位 190），转 90° 流动时 270 到 1000 粒（中位 270），只斜 5 度也是两百多粒；
                            //   只剩几粒在滚的时候是个位数。定成 400：洒下来响到一半上下，猛砸和猛流才到头。
                            //   头一回定的是 120，真机上一响起来每一帧都顶到上限，成了只有「响」和「不响」两档
    int ceiling = 90;       // 这一路音量的上限（0 到 255）。实际增益是主音量的平方乘它。
                            //   2026-12-04 用户在设备上从轻、中、响（90、150、220）里挑了轻
    float riseMs = 15.0f;   // 响度往上走的时间常数（毫秒）：沙一落地就响
    float fallMs = 150.0f;  // 响度往下走的时间常数（毫秒）：落地稀了不会一顿一顿的
    float stopMs = 500.0f;  // 响度到了 0 之后过这么久，把这一路关掉
};

class SoundLevel {
public:
    SoundParams p;

    // 归零：进小程序的时候调。不放，也不响
    void reset() {
        level_ = 0.0f;
        quietMs_ = 0.0f;
        playing_ = false;
    }

    // 每帧调一次。landed：这一帧落地的沙粒数；frameMs：这一帧有多久。返回这一路的音量（0 到 255）。
    // 读不到传感器、这一帧没走物理的，也要调（landed 给 0），响度才会淡下去
    uint8_t update(int landed, float frameMs) {
        const float target = std::min(1.0f, static_cast<float>(std::max(landed, 0)) / static_cast<float>(std::max(p.full, 1)));
        const float ms = std::min(std::max(frameMs, 1.0f), 200.0f);   // 主循环卡住的那一帧别算进去太多
        const float tau = target > level_ ? p.riseMs : p.fallMs;
        level_ += (target - level_) * (ms / (ms + tau));
        if (target == 0.0f && level_ < 0.01f) level_ = 0.0f;           // 免得尾巴上永远剩一点点
        if (level_ > 0.0f) {
            quietMs_ = 0.0f;
            playing_ = true;
        } else if (playing_) {
            quietMs_ += ms;
            if (quietMs_ >= p.stopMs) playing_ = false;
        }
        return static_cast<uint8_t>(level_ * static_cast<float>(p.ceiling) + 0.5f);
    }

    // 这一路该不该在放。由假变真的时候开始放，由真变假的时候停掉
    bool playing() const { return playing_; }
    // 现在的响度，0 到 1
    float level() const { return level_; }

private:
    float level_ = 0.0f;     // 平滑之后的响度，0 到 1
    float quietMs_ = 0.0f;   // 响度到了 0 之后过了多久
    bool playing_ = false;
};

}  // namespace sand
