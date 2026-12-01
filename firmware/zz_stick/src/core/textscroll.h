#pragma once
#include <cstddef>
namespace textscroll {
// 正文区的显示位置，与硬件无关，不管画。
// 正文比一屏长的时候，由人短按 K1 一行一行往下看；已经在最后一屏时再按一下，就回到开头
struct Scroller {
    size_t top = 0;              // 正文区显示的第一行是正文的第几行

    void reset() { top = 0; }

    // 往下挪一行。正文不超过一屏时挪不动。返回有没有变化
    bool stepDown(size_t line_count, size_t rows) {
        if (line_count <= rows) return false;
        top = (top + rows >= line_count) ? 0 : top + 1;
        return true;
    }

    // 后面还有没显示到的内容
    bool more(size_t line_count, size_t rows) const { return line_count > rows && top + rows < line_count; }
};
}
