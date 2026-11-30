#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace lineframer {
struct LineFramer {
    std::string buf;
    // 一行超过 4KB 之后不再往后追加，防止撑爆内存；等换行符来了，照常交出截断后的这一行
    static constexpr size_t kMaxLine = 4096;
    std::vector<std::string> feed(const uint8_t* data, size_t len) {
        std::vector<std::string> out;
        for (size_t i = 0; i < len; ++i) {
            char c = static_cast<char>(data[i]);
            if (c == '\n') { if (!buf.empty()) out.push_back(buf); buf.clear(); }
            else if (buf.size() < kMaxLine) buf += c;
        }
        return out;
    }
};
// 把一条消息按每片最多 chunk 字节切开，末尾补换行
inline std::vector<std::string> chunks(const std::string& line, size_t chunk) {
    std::vector<std::string> out;
    std::string s = line + "\n";
    for (size_t i = 0; i < s.size(); i += chunk) out.push_back(s.substr(i, chunk));
    return out;
}
}
