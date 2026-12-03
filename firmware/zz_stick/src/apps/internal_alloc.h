#pragma once
// 两个内存分配器，给小程序里那些每一步都要用的大数组。
//
// Arduino 上默认的分配器把东西放在 PSRAM 里。每一步都要一粒一粒、一格一格地取的数组，放远了慢：
// 2026-12-02 在真机上量过（那是每一步都把所有沙过一遍的旧做法）：全放 PSRAM 里一帧 25 到 30 毫秒，
// 全放内部内存里 18 到 21 毫秒。所以分两种：
//   InternalAlloc 放内部内存，给每一步都要取的；
//   PsramAlloc 放 PSRAM，给每帧只顺着走一两遍的大数组，省下内部内存留给别的地方。
// 两个都会在想要的那种内存不够的时候退回到另一种：慢一点，可是不会失败
#include <esp32-hal-psram.h>
#include <stddef.h>
#include <stdlib.h>

// 放内部内存
template <typename T>
struct InternalAlloc {
    using value_type = T;
    InternalAlloc() = default;
    template <typename U>
    InternalAlloc(const InternalAlloc<U>&) {}
    T* allocate(size_t n) {
        void* p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM);
        if (!p) abort();                  // 两边都没有了，到这一步说明设备已经不行了
        return static_cast<T*>(p);
    }
    void deallocate(T* p, size_t) { heap_caps_free(p); }
    template <typename U>
    bool operator==(const InternalAlloc<U>&) const {
        return true;
    }
    template <typename U>
    bool operator!=(const InternalAlloc<U>&) const {
        return false;
    }
};

// 放 PSRAM
template <typename T>
struct PsramAlloc {
    using value_type = T;
    PsramAlloc() = default;
    template <typename U>
    PsramAlloc(const PsramAlloc<U>&) {}
    T* allocate(size_t n) {
        void* p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!p) p = heap_caps_malloc(n * sizeof(T), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!p) abort();
        return static_cast<T*>(p);
    }
    void deallocate(T* p, size_t) { heap_caps_free(p); }
    template <typename U>
    bool operator==(const PsramAlloc<U>&) const {
        return true;
    }
    template <typename U>
    bool operator!=(const PsramAlloc<U>&) const {
        return false;
    }
};
