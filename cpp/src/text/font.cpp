#include "text/font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "gfx/painter.h"
#include "platform/embedded.h"
#include "platform/paths.h"
#include "text/font_pack.h"

#ifndef AETHERUI_FONT_DIR
#define AETHERUI_FONT_DIR ""
#endif

namespace aether {
namespace {

constexpr int kAtlasSize = 1024;
constexpr int kAtlasPad = 1;

bool is_cjk(uint32_t cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFF00 && cp <= 0xFF60) || (cp >= 0x3000 && cp <= 0x303F);
}

/// 不允许出现在行首的标点（避免「。」「，」被顶到下一行开头）。
bool no_break_before(uint32_t cp) {
    switch (cp) {
        case U'，':
        case U'。':
        case U'、':
        case U'；':
        case U'：':
        case U'？':
        case U'！':
        case U'）':
        case U'】':
        case U'」':
        case U'』':
        case U'》':
        case U'〉':
        case U'”':
        case U'’':
        case U'…':
        case U'·':
            return true;
        default:
            return false;
    }
}

uint32_t next_codepoint(const char*& p) {
    const auto* s = reinterpret_cast<const unsigned char*>(p);
    auto continuation = [](unsigned char c) { return (c & 0xC0) == 0x80; };

    if (s[0] < 0x80) {
        p += 1;
        return s[0];
    }
    if ((s[0] & 0xE0) == 0xC0 && continuation(s[1])) {
        const uint32_t cp = ((s[0] & 0x1Fu) << 6) | (s[1] & 0x3Fu);
        p += 2;
        return cp;
    }
    if ((s[0] & 0xF0) == 0xE0 && continuation(s[1]) && continuation(s[2])) {
        const uint32_t cp = ((s[0] & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu);
        p += 3;
        return cp;
    }
    if ((s[0] & 0xF8) == 0xF0 && continuation(s[1]) && continuation(s[2]) && continuation(s[3])) {
        const uint32_t cp = ((s[0] & 0x07u) << 18) | ((s[1] & 0x3Fu) << 12) |
                            ((s[2] & 0x3Fu) << 6) | (s[3] & 0x3Fu);
        p += 4;
        return cp;
    }
    p += 1;
    return U'?';
}

struct Item {
    uint32_t cp = 0;
    const Glyph* glyph = nullptr;
    float advance = 0.0f;
    bool newline = false;
    bool space = false;
};

}  // namespace

namespace {
/// 缓存上限：超过就整体清空（界面文案数量有限，不需要精细淘汰）。
constexpr size_t kLayoutCacheLimit = 1024;
constexpr size_t kMeasureCacheLimit = 4096;
}  // namespace

TextRenderer::TextRenderer() : atlas_(static_cast<size_t>(kAtlasSize) * kAtlasSize, 0) {}

TextRenderer::~TextRenderer() {
    for (FT_Face face : faces_) {
        FT_Done_Face(face);
    }
    if (library_ != nullptr) {
        FT_Done_FreeType(library_);
    }
}

bool TextRenderer::init() {
    if (library_ != nullptr) {
        return true;
    }
    return FT_Init_FreeType(&library_) == 0;
}

int TextRenderer::add_face(const char* path) {
    if (library_ == nullptr || path == nullptr) {
        return -1;
    }
    FT_Face face = nullptr;
    if (FT_New_Face(library_, path, 0, &face) != 0) {
        return -1;
    }
    FT_Select_Charmap(face, FT_ENCODING_UNICODE);
    faces_.push_back(face);
    return static_cast<int>(faces_.size()) - 1;
}

int TextRenderer::add_face_memory(const void* data, size_t size) {
    if (library_ == nullptr || data == nullptr || size == 0) {
        return -1;
    }
    // FreeType 不拷贝内存字体：由 TextRenderer 持有这份字节（解压出来的字体也走这里）。
    font_buffers_.emplace_back(static_cast<const uint8_t*>(data),
                               static_cast<const uint8_t*>(data) + size);
    const std::vector<uint8_t>& buffer = font_buffers_.back();
    FT_Face face = nullptr;
    if (FT_New_Memory_Face(library_, buffer.data(), static_cast<FT_Long>(buffer.size()), 0,
                           &face) != 0) {
        font_buffers_.pop_back();
        return -1;
    }
    FT_Select_Charmap(face, FT_ENCODING_UNICODE);
    faces_.push_back(face);
    return static_cast<int>(faces_.size()) - 1;
}

int TextRenderer::pick_face(uint32_t cp) const {
    for (size_t i = 0; i < faces_.size(); ++i) {
        if (FT_Get_Char_Index(faces_[i], cp) != 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int TextRenderer::face_for(int face_index, uint32_t cp) const {
    if (faces_.empty()) {
        return -1;
    }
    const int wanted = std::clamp(face_index, 0, face_count() - 1);
    if (FT_Get_Char_Index(faces_[static_cast<size_t>(wanted)], cp) != 0) {
        return wanted;
    }
    return pick_face(cp);
}

bool TextRenderer::atlas_alloc(int w, int h, int& x, int& y) {
    if (w <= 0 || h <= 0 || w + kAtlasPad * 2 > kAtlasSize || h + kAtlasPad * 2 > kAtlasSize) {
        return false;
    }
    if (shelf_x_ + w + kAtlasPad > kAtlasSize) {
        shelf_x_ = kAtlasPad;
        shelf_y_ += shelf_h_ + kAtlasPad;
        shelf_h_ = 0;
    }
    if (shelf_y_ + h + kAtlasPad > kAtlasSize) {
        return false;
    }
    x = shelf_x_;
    y = shelf_y_;
    shelf_x_ += w + kAtlasPad;
    shelf_h_ = std::max(shelf_h_, h);
    return true;
}

bool TextRenderer::load_glyph(int face_index, int px, uint32_t cp, Glyph& out) {
    FT_Face face = faces_[static_cast<size_t>(face_index)];
    if (FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(px)) != 0) {
        return false;
    }
    const FT_UInt index = FT_Get_Char_Index(face, cp);
    if (index == 0) {
        return false;
    }
    if (FT_Load_Glyph(face, index, FT_LOAD_RENDER) != 0) {
        return false;
    }

    const FT_GlyphSlot slot = face->glyph;
    out.valid = true;
    out.advance = static_cast<float>(slot->advance.x) / 64.0f;
    out.left = slot->bitmap_left;
    out.top = slot->bitmap_top;
    out.w = static_cast<int>(slot->bitmap.width);
    out.h = static_cast<int>(slot->bitmap.rows);

    if (out.w <= 0 || out.h <= 0) {
        return true;  // 空格等无位图字形，只需要 advance
    }

    int ax = 0;
    int ay = 0;
    if (!atlas_alloc(out.w, out.h, ax, ay)) {
        out.valid = false;
        return false;
    }
    out.gx = ax;
    out.gy = ay;

    const int pitch = std::abs(slot->bitmap.pitch);
    const uint8_t* src = slot->bitmap.buffer;
    for (int row = 0; row < out.h; ++row) {
        std::memcpy(&atlas_[static_cast<size_t>(ay + row) * kAtlasSize + ax], src + static_cast<size_t>(row) * pitch,
                    static_cast<size_t>(out.w));
    }
    return true;
}

const Glyph& TextRenderer::glyph(int face_index, float size, uint32_t cp) {
    const int px = std::max(1, static_cast<int>(std::lround(size)));
    const GlyphKey key{face_index, px, cp};
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        return it->second;
    }

    Glyph loaded;
    if (!load_glyph(face_index, px, cp, loaded)) {
        loaded = missing_;
        loaded.valid = false;
        loaded.advance = size * 0.5f;
    }
    auto [inserted, _] = cache_.emplace(key, loaded);
    return inserted->second;
}

float TextRenderer::ascent(int face_index, float size) {
    if (faces_.empty()) {
        return size * 0.8f;
    }
    FT_Face face = faces_[static_cast<size_t>(std::clamp(face_index, 0, face_count() - 1))];
    FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(std::max(1, static_cast<int>(std::lround(size)))));
    return static_cast<float>(face->size->metrics.ascender) / 64.0f;
}

float TextRenderer::measure(const char* utf8, int face_index, float size) {
    if (utf8 == nullptr || faces_.empty()) {
        return 0.0f;
    }
    const MeasureKey key{utf8, face_index, size};
    if (kMeasureCacheLimit > 0) {
        if (const auto hit = measure_cache_.find(key); hit != measure_cache_.end()) {
            return hit->second;
        }
    }
    float width = 0.0f;
    const char* p = utf8;
    while (*p != '\0') {
        const uint32_t cp = next_codepoint(p);
        if (cp == U'\n') {
            break;
        }
        const int picked = pick_face(cp);
        if (picked < 0) {
            continue;
        }
        width += glyph(picked, size, cp).advance;
    }
    if (measure_cache_.size() < kMeasureCacheLimit) {
        measure_cache_.emplace(key, width);
    }
    return width;
}

TextLayout TextRenderer::layout(const char* utf8, const TextFormat& fmt) {
    TextLayout result;
    result.italic = fmt.italic;
    if (utf8 == nullptr || faces_.empty()) {
        return result;
    }

    const LayoutKey key{utf8,        fmt.face,        fmt.size,
                        fmt.line_height, fmt.max_width, fmt.align,
                        fmt.italic,  fmt.force_face};
    if (kLayoutCacheLimit > 0) {
        if (const auto hit = layout_cache_.find(key); hit != layout_cache_.end()) {
            return hit->second;
        }
    }
    // 写完缓存再返回，避免每个 return 分支都重复写。
    const auto finish = [this, &key](const TextLayout& value) {
        if (kLayoutCacheLimit == 0) {
            return value;
        }
        if (layout_cache_.size() >= kLayoutCacheLimit) {
            layout_cache_.clear();
        }
        layout_cache_.emplace(key, value);
        return value;
    };

    std::vector<Item> items;
    items.reserve(std::strlen(utf8));
    {
        const char* p = utf8;
        while (*p != '\0') {
            const uint32_t cp = next_codepoint(p);
            Item item;
            item.cp = cp;
            if (cp == U'\n') {
                item.newline = true;
                items.push_back(item);
                continue;
            }
            const int picked = fmt.force_face ? face_for(fmt.face, cp) : pick_face(cp);
            if (picked >= 0) {
                item.glyph = &glyph(picked, fmt.size, cp);
                item.advance = item.glyph->advance;
            } else {
                item.advance = fmt.size * 0.5f;
            }
            item.space = (cp == U' ');
            items.push_back(item);
        }
    }

    const size_t n = items.size();
    if (n == 0) {
        return finish(result);
    }

    // 前缀和：任意行宽 = prefix[end] - prefix[start]。
    std::vector<float> prefix(n + 1, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        prefix[i + 1] = prefix[i] + items[i].advance;
    }

    std::vector<std::pair<size_t, size_t>> lines;
    const float max_width = fmt.max_width;
    size_t start = 0;
    size_t i = 0;
    while (i < n) {
        if (items[i].newline) {
            lines.emplace_back(start, i);
            start = i + 1;
            ++i;
            continue;
        }
        if (max_width > 0.0f && prefix[i + 1] - prefix[start] > max_width && i > start) {
            size_t break_at = i;
            for (size_t k = i; k > start; --k) {
                const bool after_space = items[k - 1].space;
                const bool before_cjk = is_cjk(items[k].cp) && !no_break_before(items[k].cp);
                if (after_space || before_cjk) {
                    break_at = k;
                    break;
                }
            }
            lines.emplace_back(start, break_at);
            start = break_at;
            continue;  // 换行后重新判断，可能一行都放不下
        }
        ++i;
    }
    if (start < n) {
        lines.emplace_back(start, n);
    }
    if (lines.empty()) {
        return finish(result);
    }

    const float line_ascent = ascent(fmt.face, fmt.size);
    const float line_height = fmt.line_height > 0.0f ? fmt.line_height : fmt.size * 1.4f;
    result.height = static_cast<float>(lines.size()) * line_height;

    float widest = 0.0f;
    for (const auto& [begin, end] : lines) {
        float line_width = prefix[end] - prefix[begin];
        // 行尾空格不占布局宽度（从尾部逐个剔除，注意不能用常量 end 做循环变量）。
        size_t trimmed = end;
        while (trimmed > begin && items[trimmed - 1].space) {
            line_width -= items[trimmed - 1].advance;
            --trimmed;
        }
        widest = std::max(widest, line_width);
    }
    result.width = widest;

    for (size_t line_index = 0; line_index < lines.size(); ++line_index) {
        const auto [begin, end] = lines[line_index];
        const float line_width = prefix[end] - prefix[begin];
        const float base_x =
            fmt.align == 1 ? (std::max(max_width, widest) - line_width) * 0.5f : 0.0f;
        const float baseline = static_cast<float>(line_index) * line_height + line_ascent;

        float pen = base_x;
        for (size_t k = begin; k < end; ++k) {
            const Item& item = items[k];
            if (item.glyph != nullptr && item.glyph->valid && item.glyph->w > 0 && item.glyph->h > 0) {
                PlacedGlyph placed;
                placed.atlas_x = item.glyph->gx;
                placed.atlas_y = item.glyph->gy;
                placed.w = item.glyph->w;
                placed.h = item.glyph->h;
                placed.x = std::round(pen + static_cast<float>(item.glyph->left));
                placed.y = std::round(baseline - static_cast<float>(item.glyph->top));
                result.glyphs.push_back(placed);
            }
            pen += item.advance;
        }
    }

    return finish(result);
}

void TextRenderer::draw(Painter& painter, const TextLayout& layout, float x, float y, Color color) {
    if (layout.glyphs.empty() || atlas_.empty()) {
        return;
    }
    if (!layout.italic) {
        for (const PlacedGlyph& g : layout.glyphs) {
            const uint8_t* src =
                atlas_.data() + static_cast<size_t>(g.atlas_y) * kAtlasSize + g.atlas_x;
            painter.blit_alpha(static_cast<int>(std::lround(x + g.x)),
                               static_cast<int>(std::lround(y + g.y)), src, g.w, g.h, kAtlasSize,
                               color);
        }
        return;
    }
    // 合成斜体：逐行横向错位（顶端右移），不需要额外字形缓存。
    constexpr float kSlope = 0.21f;
    for (const PlacedGlyph& g : layout.glyphs) {
        const uint8_t* base =
            atlas_.data() + static_cast<size_t>(g.atlas_y) * kAtlasSize + g.atlas_x;
        const int left = static_cast<int>(std::lround(x + g.x));
        const int top = static_cast<int>(std::lround(y + g.y));
        for (int row = 0; row < g.h; ++row) {
            const int dx = static_cast<int>(std::lround(kSlope * static_cast<float>(g.h - 1 - row)));
            painter.blit_alpha(left + dx, top + row, base + static_cast<size_t>(row) * kAtlasSize,
                               g.w, 1, kAtlasSize, color);
        }
    }
}

namespace {

/// 读一个字体文件：`.gz` 先解压到内存再交给 FreeType，裸 ttf 直接打开。
bool load_font_file(TextRenderer& text, const std::string& name_or_path) {
    std::string path = find_asset(name_or_path);
    if (path.empty()) {
        path = name_or_path;  // 绝对路径（AETHERUI_FONT_DIR）原样用
    }
    const bool packed = path.size() > 3 && path.compare(path.size() - 3, 3, ".gz") == 0;
    if (!packed) {
        return text.add_face(path.c_str()) >= 0;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(in),
                                    std::istreambuf_iterator<char>()};
    std::vector<uint8_t> plain;
    if (!unpack(data.data(), data.size(), plain)) {
        return false;
    }
    return text.add_face_memory(plain.data(), plain.size()) >= 0;
}

}  // namespace

int load_bundled_fonts(TextRenderer& text) {
    if (!text.init()) {
        return 0;
    }
    static const char* const kFiles[] = {
        "SarasaUiSC-Regular.ttf", "SarasaUiSC-Light.ttf", "SarasaUiSC-SemiBold.ttf",
        "NotoSansSymbols2-Regular.ttf", "NotoEmoji-Regular.ttf",
    };
    int loaded = 0;
    for (const char* file : kFiles) {
        // 字体优先取 `.gz`（体积约减半）：编进 exe 的资源同名带 .gz，
        // 磁盘上则先找 `.ttf.gz`、再退回裸 `.ttf`。
        const std::string packed_name = std::string(file) + ".gz";
        EmbeddedAsset embedded;
        const bool has_embedded = embedded_asset(packed_name.c_str(), embedded) ||
                                  embedded_asset(file, embedded);
        if (has_embedded) {
            std::vector<uint8_t> plain;
            const void* data = embedded.data;
            size_t size = embedded.size;
            if (is_packed(data, size)) {
                if (!unpack(data, size, plain)) {
                    continue;
                }
                data = plain.data();
                size = plain.size();
            }
            if (text.add_face_memory(data, size) >= 0) {
                ++loaded;
                continue;
            }
        }
        if (load_font_file(text, std::string("fonts/") + packed_name) ||
            load_font_file(text, std::string("fonts/") + file)) {
            ++loaded;
            continue;
        }
        if (std::strlen(AETHERUI_FONT_DIR) > 0) {
            const std::string dir = AETHERUI_FONT_DIR;
            if (load_font_file(text, dir + "/" + packed_name) ||
                load_font_file(text, dir + "/" + file)) {
                ++loaded;
            }
        }
    }
    return loaded;
}

}  // namespace aether
