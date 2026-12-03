#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

// Arduino 把固件编译成“体积尽量小”（-Os），走一遍所有沙粒的循环因此被压得很慢。
// 2026-12-01 在真机上量过（120×67 的网格）：同样的循环，默认的编译选项下比按速度优化慢一半。
// 所以 Field 整个换成按速度优化。
//
// 要加在整个结构体上，不能只加在最里层的函数上：编译器不给优化选项不同的函数做内联。2026-12-02 试过只给
// step 加，它调用的十来个小函数（isEmpty、slide、land……）全被单独编译了出来，每粒沙每一步要做十来次
// 真正的函数调用，一帧 3 步要 25 到 30 毫秒。
// clang 不认这个属性（Mac 上的主机测试用的是 clang），空着
#if defined(__GNUC__) && !defined(__clang__)
#define SAND_FAST __attribute__((optimize("O2")))
#define SAND_INLINE __inline__ __attribute__((always_inline))   // step 每一粒沙都要调的小函数，必须内联进去
#else
#define SAND_FAST
#define SAND_INLINE __inline__
#endif

namespace sand {

// 沙粒怎么动。思路来自 Adafruit_PixelDust（每粒沙有自己的位置和速度），改了五处，都是量过才改的：
//
// 1. 飞在空中的沙谁也不挡，也不占格子；只有停下来的沙才占格子。
//    PixelDust 里所有沙都占格子，一整块沙里只有露在外面的一层能动，转 90° 要 300 多帧才流完；
//    这样改了之后一整块沙同时起飞，转 90° 一百多帧。
// 2. 停下来的沙按休止角来滑（侧面和斜前方都空就起飞），落地之后堆是稳的，能停住。
//    PixelDust 靠随机扰动让沙流动，永远停不下来。
// 3. 每一步只看“旁边刚变过”的停着的沙，不是把所有沙都过一遍（见 Field 里“停着的沙什么时候要重新看”）。
//    2026-12-02 真机上量过：每一步都过一遍的话，一帧 18 毫秒里九成花在两千多粒停着的沙上，
//    只剩几十粒在飞的时候也是满负荷；改成这样之后一帧 6 到 10 毫秒，正在飞的沙多才忙。
// 4. 落地找空格子的最后一步不把整个屏幕一格一格扫一遍：每条线存一个位图（哪些格子空着），停满的线跳过，
//    有空格的线用位运算直接算出离自己最近的空格（见 land 前面的说明）。
//    这一处只是快了，先找哪儿、后找哪儿一点没变：和改之前那版做过新旧逐帧对比，1200 个随机场景、33 万帧，
//    每一粒沙的位置和速度都一样。用户晃设备的时候，一步里会有几千粒沙同时找空格子：扫全屏的那一版
//    有一帧卡了 6.6 秒（2026-12-03），现在最凶的晃法下偶尔有一帧 0.12 秒。
// 5. 飞着的沙一步挪 2 格（Params 的 flySpeed），不是 1 格。用户嫌整层沙掉下来慢（2026-12-03），
//    1 到 4 倍在设备上试过，挑了 2 倍：掉下来快一倍，晃起来还不算重。每粒沙的速度、受的重力、随机扰动、
//    起飞和被甩的初速度都放大 2 倍，位置沿着路一小段一小段地挪（见 fly）。停着的沙怎么滑、怎么堆没动。
//    代价是晃设备的时候重一些：一帧物理的平均从 21 到 34 毫秒变成 29 到 56 毫秒。
//
// 量过的数（都是 120×67、35%、2800 粒上下、一帧 3 步）：
//   1 格的时候（2026-12-02，Mac 上 200 个随机种子）：立着落下 41 帧上下；颠倒 26 帧上下，下落中沙层的厚度
//   从 28 行拉到 48 行；转 90° 90 到 190 帧（看沙块原先在哪儿）；最后都能停稳，停下之后一步都不走。
//   2 格（2026-12-03，Mac 上 20 个随机种子）：进小程序洒下来 12 帧九成落地、22 帧落稳；颠倒转完之后 15 帧
//   九成落地、20 帧落稳，下落中最厚 47 行（落定时 30 行上下）；转 90° 100 帧上下。
//   2 格在真机上：落下时物理一帧 11 毫秒，颠倒、转向 20 到 22 毫秒，最忙的一帧 34 到 45 毫秒；晃设备的时候
//   平均 29 到 56 毫秒，最忙的一帧 0.12 秒；都停下来之后不到 0.1 毫秒。
struct Params {
    int accel = 32;         // 1g 的加速度（每步走多少，定点），再乘每粒沙自己的系数
    int damping = 224;      // 每步速度乘以它/256。最快速度大约是加速度的 8 倍
    int jitter = 8;         // 在空中的沙每步加的随机扰动：减去这个数，再加一个 0 到 2×jitter-1 的随机数。
                            // 要求是 2 的乘方：随机数用取低位得到的，不做除法（ESP32 上除法是软件算的，很慢）
    int rest = 1;           // 休止角：1 是 45 度，2 是约 27 度
    int steps = 3;          // 一帧走几步
    int minSpeed = 90;      // 每粒沙的最快速度在 minSpeed..255 之间，各不相同。落起来才散得开
    int minGravity = 102;   // 每粒沙受的重力在 minGravity..154 之间（128 是 1 倍）
    int startDelay = 3;     // 前面空了之后，最多晚几步才开始掉（每粒沙不一样）。要是 2 的乘方减 1，道理同上
    int startSpeed = 85;    // 前面空了起飞时的初速度，是这粒沙最快速度的几分之几（255 是全速）
    int flySpeed = 2;       // 飞着的沙一步最多挪几格（1 到 4）。每粒沙的速度、受的重力、随机扰动、起飞和被甩的
                            // 初速度都按它放大；位置是一小段一小段挪过去的（见 fly）。
                            // 2 是 2026-12-03 用户在设备上从 1 到 4 倍里挑的：整层沙掉下来快一倍，晃起来还不算重
};

SAND_INLINE uint32_t nextRandom(uint32_t& state) {
    uint32_t x = state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return state = x;
}

// 斜线 (侧面 rest 格, 往前 1 格) 长度的倒数，放大 256 倍。1 格对应 45 度，2 格对应约 27 度
constexpr int slideScale(int rest) { return rest == 1 ? 181 : rest == 2 ? 114 : 76; }

// 把重力（单位 g）换算成这一步给速度加多少（定点），再从这两个数里看“往前”是上下还是左右：
// 哪边更竖直就算哪边。只归成上下左右 4 种，只用来判断停着的沙托没托住、要不要滑；
// 在空中的沙用的是真正的重力分量，所以斜着的时候沙是斜着飞的。
// （归成 8 种试过：正好 45 度的时候，沙面被判成稳的，斜着拿沙反而不流）
// 方向一定从取整以后的 ax、ay 里看，不能拿原来的浮点数另比一次：两边在 45 度附近会说得不一样，
// 一边说换了方向、一边没换（2026-12-02 用随机乱转的检查找出来的）
struct Gravity {
    int ax, ay;          // 这一步给速度加多少
    int fx, fy;          // 往前的方向：(-1, 0)、(1, 0)、(0, -1)、(0, 1)
};
constexpr Gravity measureGravity(float gx, float gy, int accel) {
    Gravity g{};
    g.ax = static_cast<int>(gx * accel + (gx >= 0 ? 0.5f : -0.5f));
    g.ay = static_cast<int>(gy * accel + (gy >= 0 ? 0.5f : -0.5f));
    const bool vertical = g.ay >= g.ax ? g.ay >= -g.ax : -g.ay >= g.ax;
    g.fx = vertical ? 0 : (g.ax > 0 ? 1 : -1);
    g.fy = vertical ? (g.ay > 0 ? 1 : -1) : 0;
    return g;
}

struct Grain {
    int16_t x, y;           // 位置，1 格 = 256
    int16_t vx, vy;         // 速度，每步走多少，同样定点
    uint8_t kind;           // 颜色
    uint8_t maxSpeed;       // 这粒沙每步最多走多少
    uint8_t gravity;        // 这粒沙受的重力是 accel 的多少（128 是 1 倍）
    uint8_t flying : 1;     // 1：在空中
    uint8_t dirty : 1;      // 停着，要重新看一眼，而且已经在名单上：旁边刚有沙起飞，或者自己刚停下
    uint8_t delay : 6;      // 在空中，可是还没开始动：还要等几步
};
static_assert(sizeof(Grain) == 12, "一粒沙 12 个字节。每步要成千上万次地取它，别让它变大");

// 一屏沙。格子里存的数：0 是空的，1、2 是两种颜色的沙粒。
//
// 网格怎么变成屏幕上的画面：进小程序时整屏画一遍，然后每帧走几步（frame），再把变了格子报告出去
// （reportChanges），画屏幕的人只管把变了的格子改成现在的值。
//
// 停着的沙什么时候要重新看：一粒沙挪不挪，只看它前面那一格空不空、侧面和斜前方空不空。别的格子怎么变
// 都跟它没关系；有沙停进这几格里，只会让它更不能动。所以只有这几格里有沙起飞了，它才要重新看一眼。每走一步：
//   - 名单（wakeList）上是等着重新看的停着的沙。某一格里有沙起飞，挪不挪要看这一格的那几粒就进名单（wake）；
//     刚停下的沙自己也进名单。
//   - 名单按“靠着重力那一头的先”走一遍：下面的先起飞、把格子让出来，上面的跟着起飞，一整块悬空的沙就走一遍
//     全起来了。走的过程中新叫醒的，这一步也看。
//   - 再走一遍在空中的沙（aloft）。它们谁也不挡，先后没关系。
// 方向换了、刚铺好沙，停着的沙全部进名单。都停稳之后名单是空的，一步都不用走。
//
// Alloc 是给每一步都要取的几块数组用的内存分配器，默认的就行。固件里换成放在内部内存里的那种：默认的分配器
// 在 PSRAM 里，走一遍沙粒慢四分之一（2026-12-02 真机上量过，见小程序 sand.cpp）。
// ColdAlloc 是给每帧只顺着走一两遍的大数组用的，固件里放在 PSRAM 里，省下内部内存
template <typename Alloc = std::allocator<Grain>, typename ColdAlloc = std::allocator<uint8_t>>
SAND_FAST struct Field {
    template <typename T>
    using Rebind = typename std::allocator_traits<Alloc>::template rebind_alloc<T>;
    template <typename T>
    using Cold = typename std::allocator_traits<ColdAlloc>::template rebind_alloc<T>;

    int w, h;                                       // 网格多大
    Params p;
    std::vector<Grain, Rebind<Grain>> grains;
    std::vector<uint8_t, Cold<uint8_t>> cells;      // 现在每一格是什么
    std::vector<uint16_t, Rebind<uint16_t>> owner;  // 每一格停着的是第几粒沙（下标加 1），0 是没有停着的沙
    std::vector<uint8_t, Rebind<uint8_t>> airborne; // 每一格里在空中的沙有几粒（可以不止一粒）

    // 建的时候不占内存。几块格子大小的数组等铺沙、摆沙的时候才建（makeArrays）
    explicit Field(int w_, int h_) : w(w_), h(h_) {}

    SAND_INLINE bool inside(int px, int py) const { return px >= 0 && px < w && py >= 0 && py < h; }
    // 这一格有停着的沙
    SAND_INLINE bool occupied(int px, int py) const { return inside(px, py) && owner[cell(px, py)] != 0; }
    // 这一格没有停着的沙（屏幕外面不算空）
    SAND_INLINE bool isEmpty(int px, int py) const { return inside(px, py) && owner[cell(px, py)] == 0; }
    // 这一格能不能给停下来的沙用：没有停着的沙，也没有在空中的沙。
    // 在空中的沙不登记，光看 owner 看不见它；不挡的话它会被埋在里面，再也停不下来
    SAND_INLINE bool freeFor(int px, int py) const { return isEmpty(px, py) && airborne[cell(px, py)] == 0; }

    // 几块格子大小的数组。铺沙、摆沙的时候才建；小程序退出时把整个 Field 换成一个新的，它们就都放掉了，
    // 内部内存留给别的小程序
    void makeArrays() {
        if (!owner.empty()) return;
        const size_t size = static_cast<size_t>(w) * static_cast<size_t>(h);
        cells.assign(size, 0);
        shown_.assign(size, 0);
        owner.assign(size, 0);
        airborne.assign(size, 0);
        bucket.assign(2 * (w + h) + 1, 0);
    }

    // 开局铺沙：每个格子有 density 这么大的概率有一粒，两种颜色随机，都是停着的。同一个 seed 铺出来的一样
    void scatter(uint32_t seed, float density) {
        makeArrays();
        grains.clear();
        // 先把位置留够。数组要的是连着的一整块，一粒一粒往里放的话要反复搬家，在内部内存里搬不动
        grains.reserve(static_cast<size_t>(w * h * density) + w * h / 20 + 16);
        std::fill(owner.begin(), owner.end(), 0);
        std::memset(airborne.data(), 0, airborne.size());
        linesStale_ = true;
        rng = seed;
        uint32_t random = seed;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                random = random * 1664525u + 1013904223u;
                if (((random >> 8) & 0xFFFF) < density * 65536.0f) place(x, y, ((random >> 28) & 1) ? 1 : 2);
            }
        aloft.clear();
        wakeList.clear();
        awake = 0;
        flyingCount = 0;
        checkAll = true;
        rasterize();
        shown_ = cells;
    }

    // 放一粒停着的沙。那一格已经有停着的沙就不放，返回 false。小程序里只有开局铺沙用到；
    // 测试里用来摆出想要的样子
    bool place(int px, int py, uint8_t kind) {
        makeArrays();
        if (!isEmpty(px, py)) return false;
        owner[cell(px, py)] = static_cast<uint16_t>(grains.size() + 1);
        linesStale_ = true;                           // 绕过 park 改了 owner：位图要重建
        Grain g{};
        g.x = static_cast<int16_t>(px * 256 + 128);
        g.y = static_cast<int16_t>(py * 256 + 128);
        g.kind = kind;
        g.maxSpeed = static_cast<uint8_t>(p.minSpeed + nextRandom(rng) % static_cast<uint32_t>(256 - p.minSpeed));
        g.gravity = static_cast<uint8_t>(p.minGravity + nextRandom(rng) % static_cast<uint32_t>(155 - p.minGravity));
        grains.push_back(g);
        checkAll = true;
        return true;
    }

    // 把每粒沙写进 cells（颜色）。在空中的两粒挤在一格时只算一粒
    void rasterize() {
        std::memset(cells.data(), 0, cells.size());
        for (const Grain& g : grains) cells[cell(g.x >> 8, g.y >> 8)] = g.kind;
    }

    // 把上次报告之后变了的格子交给 paint(格子的下标, 现在的值)，然后记下：到现在为止都报告过了。
    // 返回有没有变化。每帧调一次。
    // “上次报告之后”是关键：不能定成“这一帧之前”，也不能定成“最后一步之前”。前者会让中途放进去的沙粒
    // 漏掉；后者只报告最后一步的变化，前面几步里挪走的沙，原来的位置就永远留在屏幕上了
    // （2026-12-01 真机上出过：屏幕上留满了开局那一层沙）
    template <typename Paint>
    bool reportChanges(Paint&& paint) {
        rasterize();
        bool changed = false;
        for (size_t k = 0; k < cells.size(); ++k) {
            if (cells[k] == shown_[k]) continue;
            paint(static_cast<int>(k), cells[k]);
            changed = true;
        }
        if (changed) std::memcpy(shown_.data(), cells.data(), cells.size());
        return changed;
    }

    // 走一帧。gx、gy 是重力沿屏幕 x、y 的分量（单位 g）。kick：这一帧设备被甩了一下
    void frame(float gx, float gy, bool kick) {
        landedCount = 0;
        if (std::sqrt(gx * gx + gy * gy) < 0.3f) {    // 平放着：这点分量不当重力。在空中的沙就地停下，沙悬着不动
            direction_ = 0;
            landAll();
            gx = 0;
            gy = 0;
        } else {
            const Gravity g = measureGravity(gx, gy, p.accel);
            const int direction = g.fx == 0 ? (g.fy > 0 ? 1 : 2) : (g.fx > 0 ? 3 : 4);   // 下、上、右、左
            if (direction != direction_) {            // 换了方向（刚从平放拿起来也算）：停着的沙都要重新看
                checkAll = true;
                direction_ = direction;
            }
        }
        if (kick) kickAll();
        const Gravity g = measureGravity(gx, gy, p.accel);
        const uint32_t mask = 2 * p.jitter - 1;
        for (int s = 0; s < p.steps; ++s) step(g, mask);
    }

    int awake = 0;                                   // 上一步走完，挪过格子的沙粒数
    int flyingCount = 0;                             // 在空中的沙粒数
    long landLooks = 0;                              // 检查用的：找空格子的时候一共看了多少格（每看一格加一）
    int landedCount = 0;                             // 这一帧里落地的沙粒数（在空中的沙停下来的几次）。给声音用的，每帧开头归零

    // 检查用的。按 gx、gy 这个重力，停着的沙里“现在就能动”的是指：前面空了，或者能往侧面滑。
    //   restless()：这样的沙有几粒。沙停稳之后应该是 0。
    //   unscheduled()：这样的沙里，不在名单上的有几粒。除了平放着，任何时刻都应该是 0：不是 0 就说明有该动的沙
    //                  没被叫醒，只是在等别的沙落过来把它挡住
    int restless(float gx, float gy) const { return movable(measureGravity(gx, gy, p.accel), false); }
    int unscheduled(float gx, float gy) const { return movable(measureGravity(gx, gy, p.accel), true); }
    // 检查用的：每条线的位图和实际对不对得上（位图里是空格的都得真没有停着的沙，反之也一样），对不上返回几格
    int lineErrors() const {
        if (linesStale_ || lineFree_.empty()) return 0;   // 还没建，或者该重建了：用之前会重建，没什么可对的
        int errors = 0;
        for (int py = 0; py < h; ++py)
            for (int px = 0; px < w; ++px) {
                int line = 0, k = 0;
                locate(px, py, line, k);
                const bool markedFree = (lineBits(line)[k >> 5] >> (k & 31)) & 1;
                errors += markedFree == occupied(px, py);
            }
        return errors;
    }
    // 检查用的三个入口，只查不挪，用在测试里（摆好样子再问）：
    //   nearestFreeOn(line, k)：按现在的重力，第 line 条线上离位置 k 最近的空格（没有是 -1）。
    //     线是行还是列看重力：上下的时候线是行、k 是 x；左右的时候线是列、k 是 y
    //   lineHasRoom(line)：这条线上有没有空格
    //   landingSpot(gx, gy, px, py, cx, cy)：一粒沙停在 (px, py) 要找格子，可这一格已经被别的停着的沙占着。
    //     按 gx、gy 这个重力它会找到哪一格，放进 cx、cy；找不到返回 false。查完重力回到「朝下、还没走过帧」的样子
    int nearestFreeOn(int line, int k) {
        makeArrays();
        rebuildLines();
        return hasRoom(line) ? nearestFree(line, k, bigFirst()) : -1;
    }
    bool lineHasRoom(int line) {
        makeArrays();
        rebuildLines();
        return hasRoom(line);
    }
    bool landingSpot(float gx, float gy, int px, int py, int& cx, int& cy) {
        makeArrays();
        const Gravity g = measureGravity(gx, gy, p.accel);
        fx = g.fx;
        fy = g.fy;
        rebuildLines();
        const bool found = findSpot(px, py, cx, cy);
        fx = 0;                                      // 查完回到没走过帧时候的样子，下一次走帧会重新划线
        fy = 1;
        linesStale_ = true;
        return found;
    }
    // 检查用的：把第 index 粒停着的沙按 vx、vy（每步走多少，1 格 = 256）抛到空中，不等、不带别的初速度
    void launch(size_t index, int vx, int vy) {
        Grain& g = grains[index];
        makeRoom(grains.size());
        rebuildLines();                            // 起飞要改位图；还没走过帧的话位图没建
        const int px = g.x >> 8, py = g.y >> 8;
        takeOff(g, static_cast<uint16_t>(index), px, py);
        enter(px, py);
        g.vx = static_cast<int16_t>(vx);
        g.vy = static_cast<int16_t>(vy);
        g.delay = 0;
        flyingCount = static_cast<int>(aloft.size());
    }
    // 检查用的：停着的沙占了几格、数出来的在空中的粒数
    int registered() const {
        int n = 0;
        for (uint16_t v : owner) n += v != 0;
        return n;
    }
    int airborneTotal() const {
        int n = 0;
        for (uint8_t v : airborne) n += v;
        return n;
    }

private:
    std::vector<uint8_t, Cold<uint8_t>> shown_;      // 上次报告出去的时候的样子。也就是屏幕上现在的样子
    std::vector<uint16_t, Rebind<uint16_t>> wakeList;  // 名单：等着重新看的停着的沙（下标加 1）
    std::vector<uint16_t, Rebind<uint16_t>> order;     // 名单排好队的样子
    std::vector<uint16_t, Rebind<uint16_t>> aloft;     // 在空中的沙（下标加 1；0 是停下了、划掉的）
    std::vector<uint16_t, Rebind<uint16_t>> bucket;    // 给名单排队用的
    std::vector<uint32_t, Rebind<uint32_t>> lineFree_;   // 每条线上哪些格子空着，一格一位（见 rebuildLines）
    int lineWords_ = 0;                              // 每条线的位图有几个 32 位数
    bool linesVertical_ = true;                      // lineFree_ 是按重力上下建的（线是行）
    bool linesStale_ = true;                         // 位图要重建了
    uint32_t rng = 0x9E3779B9u;
    int fx = 0, fy = 1;                              // 这一步的重力归成的方向
    bool checkAll = true;                            // 下一步要把停着的沙都放进名单（方向换了、刚开始）
    int direction_ = 0;                              // 上次的重力归成哪个方向：0 平放，1 下，2 上，3 右，4 左

    SAND_INLINE size_t cell(int px, int py) const {
        return static_cast<size_t>(py) * static_cast<size_t>(w) + static_cast<size_t>(px);
    }
    // 把格子沿着侧面方向分成一条条线：重力上下的时候线是行、线上的位置是 x；左右的时候是列、位置是 y。
    // 每条线存一个位图：哪些格子没有停着的沙。找空格子的时候，整条停满的线一眼就跳过去；有空格的线，
    // 用位运算直接找到离自己最近的那个空格，不用一格一格地看。
    // 重力从上下变成左右（或者反过来）、绕过 park 和 takeOff 直接改过 owner（铺沙、甩）之后要重建
    void rebuildLines() {
        const bool vertical = fx == 0;
        if (!linesStale_ && vertical == linesVertical_ && !lineFree_.empty()) return;
        lineWords_ = ((vertical ? w : h) + 31) / 32;
        lineFree_.assign(static_cast<size_t>(vertical ? h : w) * static_cast<size_t>(lineWords_), 0);
        for (int py = 0; py < h; ++py)
            for (int px = 0; px < w; ++px)
                if (owner[cell(px, py)] == 0) setFree(px, py);
        linesVertical_ = vertical;
        linesStale_ = false;
    }

    SAND_INLINE void enter(int px, int py) { ++airborne[cell(px, py)]; }
    SAND_INLINE void leave(int px, int py) { --airborne[cell(px, py)]; }
    // (px, py) 在哪条线上、线上的位置是几
    SAND_INLINE void locate(int px, int py, int& line, int& k) const {
        if (fx == 0) { line = py; k = px; } else { line = px; k = py; }
    }
    SAND_INLINE uint32_t* lineBits(int line) { return lineFree_.data() + static_cast<size_t>(line) * static_cast<size_t>(lineWords_); }
    SAND_INLINE const uint32_t* lineBits(int line) const { return lineFree_.data() + static_cast<size_t>(line) * static_cast<size_t>(lineWords_); }
    SAND_INLINE void setFree(int px, int py) {
        int line, k;
        locate(px, py, line, k);
        lineBits(line)[k >> 5] |= 1u << (k & 31);
    }
    SAND_INLINE void clearFree(int px, int py) {
        int line, k;
        locate(px, py, line, k);
        lineBits(line)[k >> 5] &= ~(1u << (k & 31));
    }
    // 这条线上有没有空格
    SAND_INLINE bool hasRoom(int line) const {
        if (line < 0 || line >= (fx == 0 ? h : w)) return false;
        const uint32_t* bits = lineBits(line);
        for (int i = 0; i < lineWords_; ++i)
            if (bits[i]) return true;
        return false;
    }
    // 这条线上离位置 k 最近的空格。一样近取 bigFirst 那头的（位置大的，或者位置小的）；没有返回 -1
    // （调用之前先用 hasRoom 看，它也查线有没有越界）
    SAND_INLINE int nearestFree(int line, int k, bool bigFirst) const {
        const uint32_t* bits = lineBits(line);
        const int w0 = k >> 5, bit = k & 31;
        int up = -1, down = -1;                     // 往后找（位置不小于 k）和往前找（位置小于 k）
        for (int i = w0; i < lineWords_ && up < 0; ++i) {
            const uint32_t m = bits[i] & (i == w0 ? ~((1u << bit) - 1u) : 0xFFFFFFFFu);
            if (m) up = i * 32 + __builtin_ctz(m);
        }
        for (int i = w0; i >= 0 && down < 0; --i) {
            const uint32_t m = bits[i] & (i == w0 ? ((1u << bit) - 1u) : 0xFFFFFFFFu);
            if (m) down = i * 32 + 31 - __builtin_clz(m);
        }
        if (up < 0) return down;
        if (down < 0) return up;
        if (up - k == k - down) return bigFirst ? up : down;
        return up - k < k - down ? up : down;
    }
    // 沙都停稳了：没有在空中的，上一步也没有挪格子的
    SAND_INLINE bool settled() const { return flyingCount == 0 && awake == 0; }
    // 停着的沙里现在就能动的有几粒；onlyOffList 为真时只数不在名单上的
    int movable(Gravity g, bool onlyOffList) const {
        const int ffx = g.fx, ffy = g.fy;
        int n = 0;
        for (const Grain& g : grains) {
            if (g.flying || (onlyOffList && g.dirty)) continue;
            const int px = g.x >> 8, py = g.y >> 8;
            const bool can = isEmpty(px + ffx, py + ffy) ||
                             (inside(px + ffx, py + ffy) && (sideOpen(px, py, 1, -ffy, ffx, ffx, ffy) || sideOpen(px, py, -1, -ffy, ffx, ffx, ffy)));
            n += can;
        }
        return n;
    }
    // 名单、在空中的沙，最长得放下每一粒沙。走的过程中会往里加，不能半路再搬家
    void makeRoom(size_t n) {
        if (wakeList.capacity() >= n) return;
        makeArrays();
        wakeList.reserve(n);
        order.reserve(n);
        aloft.reserve(n);
    }

    // 往 s 那一侧滑得下去吗：侧面连着空 rest 格，斜前方也空。
    // ffx、ffy 是“往前”的方向，sx、sy 是侧面的方向
    SAND_INLINE bool sideOpen(int px, int py, int s, int sx, int sy, int ffx, int ffy) const {
        for (int k = 1; k <= p.rest; ++k)
            if (!isEmpty(px + s * k * sx, py + s * k * sy)) return false;
        return isEmpty(px + s * p.rest * sx + ffx, py + s * p.rest * sy + ffy);
    }

    // (cx, cy) 这一格刚有沙起飞。挪不挪要看这一格的那几粒停着的沙进名单：
    // 后面一粒（它前面空不空，看的就是这一格），两侧和两个斜后方的邻居（往侧面滑不滑，要看这一格）。
    // 已经在名单上的不重复放
    void wake(int cx, int cy) {
        const int sx = -fy, sy = fx;
        flag(cx - fx, cy - fy);
        for (int k = 1; k <= p.rest; ++k) {
            flag(cx + k * sx, cy + k * sy);
            flag(cx - k * sx, cy - k * sy);
            flag(cx - fx + k * sx, cy - fy + k * sy);
            flag(cx - fx - k * sx, cy - fy - k * sy);
        }
    }
    SAND_INLINE void flag(int px, int py) {
        if (!inside(px, py)) return;
        const uint16_t o = owner[cell(px, py)];
        if (!o) return;
        Grain& g = grains[o - 1];
        if (g.dirty) return;                          // 已经在名单上了
        g.dirty = 1;
        wakeList.push_back(o);
    }

    // 第 index 粒沙从 (px, py) 起飞：不再占格子，进“在空中”的名单，叫醒挨着它的。
    // 在空中占的是哪一格由调用的人记（enter）
    SAND_INLINE void takeOff(Grain& g, uint16_t index, int px, int py) {
        owner[cell(px, py)] = 0;
        setFree(px, py);
        g.flying = 1;
        aloft.push_back(static_cast<uint16_t>(index + 1));
        wake(px, py);
    }

    // 被托住的沙（前面那一格有停着的沙）：侧面够空、斜前方也空，说明这里的坡比休止角陡（比如一根突出来的沙柱的顶）。
    // 这粒沙跨到斜前方、起飞，带着沿斜面的初速度飞出去。只看有没有停着的沙：在空中的沙正要飞走，
    // 等它会让下一层露得慢；真挤到一格去了，飞的那粒落地时让开
    SAND_INLINE bool slide(Grain& g, uint16_t index, int px, int py, int sx, int sy) {
        const int first = (nextRandom(rng) >> 16) & 1 ? 1 : -1;    // 先试哪一侧，随机
        for (int t = 0; t < 2; ++t) {
            const int s = t ? -first : first;
            if (!sideOpen(px, py, s, sx, sy, fx, fy)) continue;
            // 先跨到斜前方那一格（那里刚确认过没有停着的沙），再带着沿斜面的初速度从那里飞。
            // 不先跨这一步的话，重力很快把它拉得竖直，还没横着越过格子边就撞上托着它的那粒沙，落回原处。
            // 初速度的大小取这粒沙的最快速度，方向是 (侧面 rest 格, 往前 1 格)。那条斜线比 1 格长，
            // 两个分量要按比例缩小：斜线长度的倒数，事先算好，不在这里开平方
            const int k = slideScale(p.rest) * g.maxSpeed * p.flySpeed >> 8;
            g.vx = static_cast<int16_t>((s * sx * p.rest + fx) * k);
            g.vy = static_cast<int16_t>((s * sy * p.rest + fy) * k);
            g.delay = 0;
            const int nx = px + s * p.rest * sx + fx, ny = py + s * p.rest * sy + fy;
            takeOff(g, index, px, py);
            g.x = static_cast<int16_t>(nx * 256 + 128);
            g.y = static_cast<int16_t>(ny * 256 + 128);
            enter(nx, ny);
            return true;
        }
        return false;
    }

    // 名单上的一粒停着的沙，重新看一眼：前面空了就起飞；被托着，可是这里的坡比休止角陡，也起飞
    SAND_INLINE void check(Grain& g, uint16_t index, int& moved) {
        g.dirty = 0;
        const int px = g.x >> 8, py = g.y >> 8;
        if (!inside(px + fx, py + fy)) return;       // 顶着屏幕边
        if (isEmpty(px + fx, py + fy)) {              // 前面空了：掉下去
            // 初速度：带一点的话，它离开这一格更快，压在它后面的沙就能早点露出来。自由落体时要的是从慢到快，所以只带一点
            const int push = g.maxSpeed * p.flySpeed * p.startSpeed >> 8;
            g.vx = static_cast<int16_t>(fx * push);
            g.vy = static_cast<int16_t>(fy * push);
            g.delay = static_cast<uint8_t>(nextRandom(rng) & p.startDelay);
            takeOff(g, index, px, py);
            enter(px, py);
        } else if (!slide(g, index, px, py, -fy, fx)) {
            return;
        }
        ++moved;
    }

    // 在空中的沙要停下：找一格给它占。自己这一格没有停着的沙就占它（同一格里别的在空中的沙以后再让）。
    // 不行就让开，分三步找，越靠后的越远，找到就停（实现在 findSpot）：
    //   1. 往后（背离重力）12 格、往侧面 6 条线之内找，越靠后、越靠侧面的越往后试。要找连在空中的沙都没有的格子
    //   2. 从窗口外面第 13 格起，顺着背离重力的方向一路往后，找第一个没有停着的沙的格子，哪怕那里还有在空中的沙
    //      （先来的留下，挤到一格去的后来再让）。被埋在一堆沙里的时候，这样能冒到这堆沙的表面
    //   3. 自己这条线上离自己最近的空格；没有就一条一条换线，先背离重力的那几条（近的先），都停满了才看朝着重力的
    //      那几条。每条线上取的也是离自己最近的空格。还是只看有没有停着的沙。沙粒比格子少，总有线有空格，
    //      所以到这一步一定找得到。
    // 这个顺序是 2026-12-02 定下来的，画面是按它验证的：近的先、往后让先、离自己最近的空格。三样都不能变：
    //   - 2026-12-03 真机上：用户晃设备的时候有一帧卡了 6.6 秒。那时候第 3 步是把整个屏幕一格一格扫一遍，
    //     沙挤成全满的一条时，一步里几千粒沙各扫几千格，Mac 上最忙的一帧扫了 926 万格。现在每条线存一个位图
    //     （哪些格子空着），停满的线一眼跳过，有空格的线用位运算直接找到离自己最近的空格。
    //   - 中间试过“头一条有空格的线上的第一个空格”，是不卡了，可是沙被往线的起头那头搬，沙堆上留出缺口。
    //   - 中间还把“先后”写成了按行号、列号排：重力朝左的时候反过来，成了先往重力那一头让。逐帧预览图上
    //     转向左那一段和 12-02 的对不上（每格差几百上千个像素），别的关系最大的几个方向倒是碰巧一样。
    //     所以换线的先后跟着重力走，并用新旧两版逐帧对比查过：一样。
    //   再往前，没有兜底的时候，挤进同一格的后来的那粒会卡在别人的格子里，永远停不下来。
    SAND_INLINE bool land(Grain& g, uint16_t index, int px, int py) {
        if (isEmpty(px, py)) return park(g, index, px, py);
        int cx = 0, cy = 0;
        if (!findSpot(px, py, cx, cy)) {            // 实在找不着（沙比格子还多才会有）：先留着，以后再让
            g.vx = 0;
            g.vy = 0;
            return false;
        }
        return park(g, index, cx, cy);
    }
    SAND_INLINE bool bigFirst() const { return fx == 0 ? fy > 0 : fx < 0; }   // 一样近的时候先取位置大的那头？
    // 找格子的三步（见上面 land 前面的说明）。找到的放进 cx、cy，返回找没找到
    SAND_INLINE bool findSpot(int px, int py, int& cx, int& cy) {
        const int sx = -fy, sy = fx;                // 侧面的方向
        const int lines = fx == 0 ? h : w;
        int home = 0, k0 = 0;
        locate(px, py, home, k0);                   // 自己这条线、在线上的位置
        // 横着挪还在同一条线上，往后挪一格才换一条线
        for (int back = 1; back <= 12; ++back) {
            int line = 0, k = 0;
            locate(px - back * fx, py - back * fy, line, k);
            if (!hasRoom(line)) continue;           // 那一条线停满了，不用看
            for (int side = 0; side <= back && side <= 6; ++side) {
                for (int sign = 0; sign < (side ? 2 : 1); ++sign) {
                    const int d = sign ? -side : side;
                    cx = px - back * fx + d * sx;
                    cy = py - back * fy + d * sy;
                    ++landLooks;
                    if (freeFor(cx, cy)) return true;
                }
            }
        }
        for (int back = 13; inside(px - back * fx, py - back * fy); ++back) {   // 窗口里的那 12 格第 1 步看过了
            ++landLooks;
            if (isEmpty(px - back * fx, py - back * fy)) {                        // 这一步横穿着那些线走，位图帮不上
                cx = px - back * fx;
                cy = py - back * fy;
                return true;
            }
        }
        // 第 3 步：先自己这条线，再一条一条换线。换线的先后跟着重力走，不是跟着行号、列号走：
        // 先背离重力的那几条，都停满了才看朝着重力的那几条（让开是往后让，不是抢到前头去）
        const int along = fx == 0 ? fy : fx;         // 重力是让线的下标（行号、列号）变大还是变小
        for (int pass = 0; pass < 2; ++pass) {
            for (int dist = pass; dist < lines; ++dist) {   // 头一遍从自己这条线（距离 0）起
                const int line = home + (pass ? dist : -dist) * along;
                if (!hasRoom(line)) continue;
                const int k = nearestFree(line, k0, bigFirst());
                if (k < 0) continue;
                cx = fx == 0 ? k : line;
                cy = fx == 0 ? line : k;
                ++landLooks;
                if (isEmpty(cx, cy)) return true;
            }
        }
        return false;
    }
    SAND_INLINE bool park(Grain& g, uint16_t index, int px, int py) {
        owner[cell(px, py)] = static_cast<uint16_t>(index + 1);
        clearFree(px, py);
        g.x = static_cast<int16_t>(px * 256 + 128);
        g.y = static_cast<int16_t>(py * 256 + 128);
        g.flying = 0;
        g.vx = 0;
        g.vy = 0;
        return true;
    }

    // 平放了：在空中的沙就地停下，找不到空格的让一让。让开的方向按“往下”算，平放时朝哪边都一样
    void landAll() {
        if (flyingCount == 0) return;
        makeRoom(grains.size());
        fx = 0;
        fy = 1;
        rebuildLines();
        aloft.clear();
        for (size_t i = 0; i < grains.size(); ++i) {
            Grain& g = grains[i];
            if (!g.flying) continue;
            const int px = g.x >> 8, py = g.y >> 8;
            if (land(g, static_cast<uint16_t>(i), px, py)) {
                leave(px, py);
            } else {                                 // 实在找不着空格：先留着，下一次平放的时候再试
                aloft.push_back(static_cast<uint16_t>(i + 1));
            }
        }
        // 平放着沙不动：谁也不用重新看
        wakeList.clear();
        for (Grain& g : grains) g.dirty = 0;
        awake = 0;
        flyingCount = static_cast<int>(aloft.size());
    }

    // 把所有沙抛到空中：设备被甩了一下
    void kickAll() {
        makeRoom(grains.size());
        std::fill(owner.begin(), owner.end(), 0);
        std::memset(airborne.data(), 0, airborne.size());
        linesStale_ = true;
        aloft.clear();
        wakeList.clear();
        for (size_t i = 0; i < grains.size(); ++i) {
            Grain& g = grains[i];
            g.flying = 1;
            g.dirty = 0;
            g.delay = 0;
            const int kick = (g.maxSpeed * p.flySpeed >> 1) + 1;   // 朝哪边、多快都随机，最大是这粒沙最快速度的一半
            g.vx = static_cast<int16_t>(static_cast<int>(nextRandom(rng) % static_cast<uint32_t>(2 * kick + 1)) - kick);
            g.vy = static_cast<int16_t>(static_cast<int>(nextRandom(rng) % static_cast<uint32_t>(2 * kick + 1)) - kick);
            enter(g.x >> 8, g.y >> 8);
            aloft.push_back(static_cast<uint16_t>(i + 1));
        }
        awake = static_cast<int>(grains.size());
        flyingCount = static_cast<int>(grains.size());
        checkAll = false;                             // 没有停着的沙了；之后落下来的会自己把邻居叫醒
    }

    // 在空中的一粒沙走一步：速度加上重力、减一点、加一点乱动，限到这粒沙自己的最快速度，再挪。
    // 一步最多挪 flySpeed 格，是沿着路一小段一小段挪过去的（每段最多 1 格），每一段都看要去的格子有没有停着的沙：
    // 撞上停着的沙或者屏幕边就停下（见 land），停在前头走过的最后一格上。挪了或者停下了，就给 moved 加一
    SAND_INLINE void fly(Grain& g, uint16_t index, int ax, int ay, uint32_t mask, int xMax, int yMax, int& moved) {
        const int j = p.jitter, damp = p.damping;
        const int reach = p.flySpeed < 1 ? 1 : p.flySpeed > 4 ? 4 : p.flySpeed;   // 一步最多挪几格
        const int opx = g.x >> 8, opy = g.y >> 8;
        if (g.delay) {                               // 还没轮到它动（这一步就耗掉最后一次等待的，接着往下飞）
            --g.delay;
            if (g.delay) return;
        }
        // 两个分量各自不超过这粒沙的最快速度；两个都大的时候（斜着飞）各压到它的 0.707 倍，
        // 合起来还是不超过最快速度。这样限，一小段里每个方向最多挪一格。
        // （按速度的大小来限要开平方，这颗芯片的浮点单元没有这条指令，每粒沙每步开一次太慢）
        // 重力、扰动、最快速度都按 reach 放大：一步挪 reach 格，就像时间走了 reach 步，只是每一步只算一次速度
        uint32_t bits = nextRandom(rng);
        int vx = ((static_cast<int>(g.vx) * damp) >> 8) + ((ax * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j) * reach;
        bits >>= 16;
        int vy = ((static_cast<int>(g.vy) * damp) >> 8) + ((ay * g.gravity * reach) >> 7) + (static_cast<int>(bits & mask) - j) * reach;
        const int ms = g.maxSpeed * reach;
        const int diag = ms * 181 >> 8;                // 181/256 约等于 0.707
        if (vx > diag || vx < -diag) {
            if (vy > diag || vy < -diag) {
                vx = vx > 0 ? (vx > diag ? diag : vx) : (vx < -diag ? -diag : vx);
                vy = vy > 0 ? (vy > diag ? diag : vy) : (vy < -diag ? -diag : vy);
            } else {
                vx = vx > 0 ? (vx > ms ? ms : vx) : (vx < -ms ? -ms : vx);
            }
        } else if (vy > diag || vy < -diag) {
            vy = vy > 0 ? (vy > ms ? ms : vy) : (vy < -ms ? -ms : vy);
        }
        g.vx = static_cast<int16_t>(vx);
        g.vy = static_cast<int16_t>(vy);
        // 位置：一小段一小段地挪。第 k 段的终点在整步的 k/reach 处，用 256/reach 的倒数乘出来，不做除法
        // （这颗芯片上除法是软件算的）
        static constexpr uint16_t kShare[5] = {0, 256, 128, 85, 64};
        int32_t cx = g.x, cy = g.y;                 // 到现在挪到哪了
        int cpx = opx, cpy = opy;
        bool stopNow = false, went = false;         // 这一步走完要停下；有没有挪出原来那一格
        for (int k = 1, part = kShare[reach]; k <= reach && !stopNow; ++k, part += kShare[reach]) {
            const bool last = k == reach;
            int32_t nx = last ? g.x + vx : g.x + ((vx * part) >> 8);   // 这一小段想到哪
            int32_t ny = last ? g.y + vy : g.y + ((vy * part) >> 8);
            bool wall = false;
            if (nx < 0) { nx = 0; wall = true; }
            else if (nx > xMax) { nx = xMax; wall = true; }
            if (ny < 0) { ny = 0; wall = true; }
            else if (ny > yMax) { ny = yMax; wall = true; }
            int npx = nx >> 8, npy = ny >> 8;
            if (npx == cpx && npy == cpy) {
                cx = nx;                            // 这一小段还没跨出这一格，只在格子里往边上挪了一点
                cy = ny;
                stopNow = wall;                     // 想出屏幕、被边挡住了的才要停
                continue;
            }
            if (occupied(npx, npy)) {               // 要去的格子有停着的沙
                bool slipped = false;
                if (npx != cpx && npy != cpy) {     // 斜着撞上：试着只走一个轴
                    const bool xFirst = std::abs(vx) >= std::abs(vy);
                    for (int t = 0; t < 2 && !slipped; ++t) {
                        const bool tryX = (t == 0) == xFirst;
                        const int ox = tryX ? npx : cpx, oy = tryX ? cpy : npy;
                        if (occupied(ox, oy)) continue;
                        if (tryX) ny = cy; else nx = cx;
                        npx = ox;
                        npy = oy;
                        slipped = true;
                    }
                }
                if (!slipped) {                     // 哪边都走不了：停在前头走过的最后一格上
                    stopNow = true;
                    break;
                }
            }
            cx = nx;                                // 这一小段走成了
            cy = ny;
            cpx = npx;
            cpy = npy;
            went = true;
        }
        if (!went) {
            if (!stopNow) {                         // 还在这一格里，只挪了不到一格
                g.x = static_cast<int16_t>(cx);
                g.y = static_cast<int16_t>(cy);
                ++moved;
                return;
            }
            leave(opx, opy);                        // 一步都没挪出去就撞上了：在原来那一格停下
            if (land(g, index, opx, opy)) {
                ++moved;
                ++landedCount;
                // 刚停下的沙自己进名单：停下的地方前面要是空的，下一步还得掉。
                // 挨着它的不用叫醒：多了一粒停着的沙，只会让别的沙更不能动，不会让哪粒能动
                g.dirty = 1;
                wakeList.push_back(static_cast<uint16_t>(index + 1));
            } else {
                enter(opx, opy);                    // 没停成：还在空中
            }
            return;
        }
        leave(opx, opy);
        g.x = static_cast<int16_t>(cx);
        g.y = static_cast<int16_t>(cy);
        enter(cpx, cpy);
        ++moved;
        if (!stopNow) return;
        leave(cpx, cpy);                            // 不在空中了
        if (land(g, index, cpx, cpy)) {
            g.dirty = 1;
            ++landedCount;
            wakeList.push_back(static_cast<uint16_t>(index + 1));
        } else {
            enter(cpx, cpy);                        // 没停成：还在空中
        }
    }

    // 走一步。g 是这一步的重力（加速度和方向），mask 是取随机扰动用的位掩码
    void step(Gravity g, uint32_t mask) {
        const int ax = g.ax, ay = g.ay;
        const size_t n = grains.size();
        if (n == 0) return;
        if (checkAll || !wakeList.empty() || !settled()) makeRoom(n);
        if (checkAll) {                                   // 方向换了、刚铺好沙：停着的沙全进名单
            wakeList.clear();
            for (size_t i = 0; i < n; ++i) {
                Grain& g = grains[i];
                g.dirty = g.flying ? 0 : 1;
                if (!g.flying) wakeList.push_back(static_cast<uint16_t>(i + 1));
            }
            checkAll = false;
        }
        // 名单是空的、沙都落地了、上一步也没有沙在动：一步都不用走。
        // 还得看有没有在空中的：想停下可是没找着格子的沙不算在动，光看“在动”会把它们冻在半空
        if (wakeList.empty() && settled()) return;
        fx = g.fx;
        fy = g.fy;
        rebuildLines();                           // 方向换了（上下变左右）、铺过沙、甩过之后，线要重划
        const int keyOffset = w + h;                 // 排序的键 = fx*px + fy*py，范围 -keyOffset+2 .. keyOffset-2

        int moved = 0;
        if (!wakeList.empty()) {
            // 名单按“靠着重力那一头的先”排好队再走：下面的先起飞、把格子让出来，上面的跟着起飞，
            // 一整块悬空的沙走一遍全起来。不排的话每粒沙要走两遍：先白看一次，等下面的走了再看一次
            std::memset(bucket.data(), 0, bucket.size() * sizeof(uint16_t));
            for (uint16_t i : wakeList) {
                const Grain& g = grains[i - 1];
                ++bucket[static_cast<size_t>(fx * (g.x >> 8) + fy * (g.y >> 8) + keyOffset)];
            }
            int place = 0;
            for (int k = 2 * keyOffset; k >= 0; --k) {
                const int c = bucket[static_cast<size_t>(k)];
                bucket[static_cast<size_t>(k)] = static_cast<uint16_t>(place);
                place += c;
            }
            order.resize(wakeList.size());
            for (uint16_t i : wakeList) {
                const Grain& g = grains[i - 1];
                order[bucket[static_cast<size_t>(fx * (g.x >> 8) + fy * (g.y >> 8) + keyOffset)]++] = i;
            }
            wakeList.clear();                         // 接下来新叫醒的排在后面
            for (uint16_t i : order) {
                Grain& g = grains[i - 1];
                if (g.dirty) check(g, static_cast<uint16_t>(i - 1), moved);
            }
        }
        // 走的过程中叫醒的，这一步也看（名单会在走的过程中变长）
        for (size_t k = 0; k < wakeList.size(); ++k) {
            Grain& g = grains[wakeList[k] - 1];
            if (g.dirty) check(g, static_cast<uint16_t>(wakeList[k] - 1), moved);
        }
        wakeList.clear();

        // 在空中的沙，挪。这一步里刚起飞的不飞，下一步再说
        const int xMax = w * 256 - 1, yMax = h * 256 - 1;
        const size_t aloftEnd = aloft.size();
        for (size_t k = 0; k < aloftEnd; ++k) {
            const uint16_t i = aloft[k];
            Grain& g = grains[i - 1];
            fly(g, static_cast<uint16_t>(i - 1), ax, ay, mask, xMax, yMax, moved);
            if (!g.flying) aloft[k] = 0;              // 停下了：划掉
        }
        size_t keep = 0;                              // 把划掉的去掉
        for (size_t k = 0; k < aloft.size(); ++k)
            if (aloft[k]) aloft[keep++] = aloft[k];
        aloft.resize(keep);
        awake = moved;
        flyingCount = static_cast<int>(keep);
    }
};

// 把加速度计的读数换成重力，顺便看出设备是不是被甩了一下。
// 读数（单位 g）静止时指向物理上方；板坐标里 X+ 是屏幕的上方，Y+ 是屏幕的左方
// （横屏、字是正的，计划 Task 5 实测的）。屏幕坐标 x 向右、y 向下，所以：
//   重力朝右的分量 = ay，重力朝下的分量 = ax
struct Tilt {
    float gx = 0, gy = 0;                  // 重力沿屏幕 x、y 的分量（单位 g），读数先平滑过
    float smoothX = 0, smoothY = 0;
    float lastX = 0, lastY = 0;            // 上一次的读数
    bool primed = false;
    bool kick = false;                     // 这一次读数比上一次跳了不少：设备被甩了一下
    float kickThreshold = 0.3f;            // 一帧里读数跳了这么多 g 以上就算
    int kickCooldown = 6;                  // 甩了一下之后，这么多帧里不再算（不然转一下设备会连着甩好几下）
    int cooldown = 0;                      // 还要等几帧

    void update(float ax, float ay) {
        if (!primed) {
            primed = true;
            smoothX = lastX = ax;
            smoothY = lastY = ay;
            kick = false;
        } else {
            const float dx = ax - lastX, dy = ay - lastY;
            if (cooldown > 0) {
                --cooldown;
                kick = false;
            } else {
                kick = dx * dx + dy * dy > kickThreshold * kickThreshold;
                if (kick) cooldown = kickCooldown;
            }
            smoothX += 0.3f * (ax - smoothX);
            smoothY += 0.3f * (ay - smoothY);
        }
        lastX = ax;
        lastY = ay;
        gx = smoothY;
        gy = smoothX;
    }
};

}  // namespace sand
