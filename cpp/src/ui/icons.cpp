#include "ui/icons.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "lunasvg.h"

namespace aether {
namespace icons {
namespace {

/// 已栅格化的图标位图（单通道覆盖率）。
struct IconBitmap {
    int size = 0;
    std::vector<uint8_t> alpha;
    bool valid = false;
};

struct Key {
    int index = 0;
    int px = 0;

    bool operator==(const Key& other) const {
        return index == other.index && px == other.px;
    }
};

struct KeyHash {
    size_t operator()(const Key& k) const {
        size_t h = static_cast<size_t>(k.index) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<size_t>(k.px) * 0xC2B2AE3D27D4EB4Full;
        return h ^ (h >> 29);
    }
};

std::unordered_map<Key, IconBitmap, KeyHash>& cache() {
    static std::unordered_map<Key, IconBitmap, KeyHash> store;
    return store;
}

const IconBitmap& bitmap(int index, int px) {
    const Key key{index, px};
    auto it = cache().find(key);
    if (it != cache().end()) {
        return it->second;
    }

    IconBitmap out;
    out.size = px;

    const IconSource& source = kIconSources[std::clamp(index, 0, kIconSourceCount - 1)];
    auto document = lunasvg::Document::loadFromData(source.svg, std::strlen(source.svg));
    if (document != nullptr) {
        const lunasvg::Bitmap bitmap = document->renderToBitmap(px, px);
        if (!bitmap.isNull()) {
            // plutovg 表面是 ARGB32（内存字节序 B,G,R,A），取 alpha 通道即覆盖率。
            out.alpha.assign(static_cast<size_t>(px) * px, 0);
            const uint8_t* pixels = bitmap.data();
            const int stride = bitmap.stride();
            for (int y = 0; y < px; ++y) {
                const uint8_t* row = pixels + static_cast<size_t>(y) * stride;
                for (int x = 0; x < px; ++x) {
                    out.alpha[static_cast<size_t>(y) * px + x] = row[x * 4 + 3];
                }
            }
            out.valid = true;
        }
    }

    auto [inserted, _] = cache().emplace(key, std::move(out));
    return inserted->second;
}

}  // namespace

int index_of(const char* name) {
    if (name == nullptr) {
        return -1;
    }
    const char* bare = name;
    const char* prefix = std::strstr(name, "icons::");
    if (prefix != nullptr) {
        bare = prefix + 7;
    }
    for (int i = 0; i < kIconSourceCount; ++i) {
        const char* entry = kIconSources[i].name;
        const char* entry_bare = std::strstr(entry, "icons::");
        entry_bare = entry_bare != nullptr ? entry_bare + 7 : entry;
        if (std::strcmp(entry_bare, bare) == 0) {
            return i;
        }
    }
    return -1;
}

const char* name_of(int index) {
    if (index < 0 || index >= kIconSourceCount) {
        return "";
    }
    return kIconSources[index].name;
}

void draw(Painter& painter, int index, float x, float y, float size, Color color, float scale) {
    if (index < 0 || index >= kIconSourceCount || size <= 0.0f || color.a <= 0.0f) {
        return;
    }
    const int px = std::max(1, static_cast<int>(std::lround(size * scale)));
    const IconBitmap& bmp = bitmap(index, px);
    if (!bmp.valid) {
        return;
    }
    painter.blit_alpha(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)),
                       bmp.alpha.data(), bmp.size, bmp.size, bmp.size, color);
}

}  // namespace icons
}  // namespace aether
