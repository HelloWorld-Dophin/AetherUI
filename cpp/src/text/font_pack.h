//! 字体压缩包：仓库里的字体以 `.ttf.gz` 存放（约减半），运行期解压到内存再交给 FreeType。
//!
//! 解压复用 FreeType 自带的 zlib（`third_party/freetype/src/gzip`），不新增第三方依赖。

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace aether {

/// 按魔数判断是不是 gzip / zlib 压缩流。
bool is_packed(const void* data, size_t size);

/// 把 gzip / zlib 流解压到 `out`（自动识别两种封装）；成功返回 true。
bool unpack(const void* data, size_t size, std::vector<uint8_t>& out);

}  // namespace aether
