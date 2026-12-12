#include "text/font_pack.h"

#include "zlib.h"  // third_party/freetype/src/gzip/zlib.h（自带实现，无外部依赖）

namespace aether {

bool is_packed(const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    if (p == nullptr || size < 2) {
        return false;
    }
    if (p[0] == 0x1F && p[1] == 0x8B) {
        return true;  // gzip
    }
    // zlib：低 4 位为 8（deflate）且前两字节组成的 16 位值是 31 的整数倍。
    const uint32_t head = (static_cast<uint32_t>(p[0]) << 8) | p[1];
    return (p[0] & 0x0F) == 8 && (p[0] >> 4) <= 7 && head % 31 == 0;
}

bool unpack(const void* data, size_t size, std::vector<uint8_t>& out) {
    out.clear();
    if (!is_packed(data, size)) {
        return false;
    }
    z_stream z{};
    // 15 + 32：窗口上限 32K，自动识别 gzip / zlib 头。
    if (inflateInit2(&z, 15 + 32) != Z_OK) {
        return false;
    }
    z.next_in = const_cast<Bytef*>(static_cast<const Bytef*>(data));
    z.avail_in = static_cast<uInt>(size);

    constexpr size_t kChunk = 1u << 20;  // 每次解 1MB，末尾按实际大小收尾
    size_t written = 0;
    int status = Z_OK;
    do {
        out.resize(written + kChunk);
        z.next_out = out.data() + written;
        z.avail_out = static_cast<uInt>(kChunk);
        status = inflate(&z, Z_NO_FLUSH);
        written += kChunk - z.avail_out;
        if (status != Z_OK && status != Z_STREAM_END) {
            out.clear();
            inflateEnd(&z);
            return false;
        }
    } while (status != Z_STREAM_END);
    out.resize(written);
    inflateEnd(&z);
    return true;
}

}  // namespace aether
