//! 字体与文本：FreeType 字形栅格化 + 单通道图集缓存 + 中英混排断行。
//!
//! 刻意不做复杂整形（不引入 HarfBuzz）：界面文案以「字宽累加」为主，
//! 中文按字断行、西文按空格断行，已足够覆盖 Fluent 风格界面的需求。

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "gfx/geometry.h"

typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;

namespace aether {

class Painter;

/// 已栅格化并进入图集的字形。
struct Glyph {
    int gx = 0;
    int gy = 0;
    int w = 0;
    int h = 0;
    int left = 0;
    int top = 0;
    float advance = 0.0f;
    bool valid = false;
};

struct TextFormat {
    /// 主字体在字体栈中的下标。
    int face = 0;
    /// 字号（像素）。
    float size = 14.0f;
    /// 行高（像素），来自排版 Token。
    float line_height = 20.0f;
    /// 换行宽度，0 表示不换行。
    float max_width = 0.0f;
    /// 0 左对齐，1 居中。
    int align = 0;
    /// 斜体：没有斜体字形，绘制时按行错位做合成倾斜。
    bool italic = false;
    /// 强制使用 `face`（缺字时才回退）；默认关，按字体栈顺序挑第一个能画的字体。
    bool force_face = false;
};

struct PlacedGlyph {
    int atlas_x = 0;
    int atlas_y = 0;
    int w = 0;
    int h = 0;
    float x = 0.0f;
    float y = 0.0f;
};

struct TextLayout {
    std::vector<PlacedGlyph> glyphs;
    float width = 0.0f;
    float height = 0.0f;
    /// 绘制时是否做合成斜体（逐行横向错位）。
    bool italic = false;
};

class TextRenderer {
public:
    TextRenderer();
    ~TextRenderer();

    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    bool init();
    /// 按顺序加入字体栈；下标越小优先级越高（回退顺序）。
    int add_face(const char* path);
    /// 从内存加载字体（打包进可执行文件的资源）；内存需在整个进程内有效。
    int add_face_memory(const void* data, size_t size);
    int face_count() const { return static_cast<int>(faces_.size()); }

    /// 字体基线到顶部的距离。
    float ascent(int face, float size);

    /// 单行文本宽度。
    float measure(const char* utf8, int face, float size);

    TextLayout layout(const char* utf8, const TextFormat& fmt);
    void draw(Painter& painter, const TextLayout& layout, float x, float y, Color color);

private:
    struct GlyphKey {
        int face = 0;
        int px = 0;
        uint32_t index = 0;

        bool operator==(const GlyphKey& other) const {
            return face == other.face && px == other.px && index == other.index;
        }
    };

    struct GlyphKeyHash {
        size_t operator()(const GlyphKey& key) const {
            size_t h = key.index * 0x9E3779B97F4A7C15ull;
            h ^= static_cast<size_t>(key.face) * 0xC2B2AE3D27D4EB4Full;
            h ^= static_cast<size_t>(key.px) * 0x165667B19E3779F9ull;
            return h ^ (h >> 29);
        }
    };

    /// 排版缓存键：界面每帧都会重排同一批文字，命中后直接复用整段排版结果。
    struct LayoutKey {
        std::string text;
        int face = 0;
        float size = 0.0f;
        float line_height = 0.0f;
        float max_width = 0.0f;
        int align = 0;
        bool italic = false;
        bool force_face = false;

        bool operator==(const LayoutKey& other) const {
            return face == other.face && size == other.size && line_height == other.line_height &&
                   max_width == other.max_width && align == other.align && italic == other.italic &&
                   force_face == other.force_face && text == other.text;
        }
    };

    struct LayoutKeyHash {
        size_t operator()(const LayoutKey& key) const {
            size_t h = std::hash<std::string>{}(key.text);
            h ^= static_cast<size_t>(key.face) * 0x9E3779B97F4A7C15ull;
            h ^= static_cast<size_t>(key.align) * 0xC2B2AE3D27D4EB4Full;
            h ^= static_cast<size_t>(key.italic) * 0x165667B19E3779F9ull;
            h ^= static_cast<size_t>(key.force_face) * 0x27D4EB2F165667C5ull;
            h ^= static_cast<size_t>(key.size * 64.0f) * 0x9E3779B97F4A7C15ull;
            h ^= static_cast<size_t>(key.line_height * 64.0f) * 0xC2B2AE3D27D4EB4Full;
            h ^= static_cast<size_t>(key.max_width * 16.0f) * 0x165667B19E3779F9ull;
            return h ^ (h >> 29);
        }
    };

    /// 单行宽度缓存的键。
    struct MeasureKey {
        std::string text;
        int face = 0;
        float size = 0.0f;

        bool operator==(const MeasureKey& other) const {
            return face == other.face && size == other.size && text == other.text;
        }
    };

    struct MeasureKeyHash {
        size_t operator()(const MeasureKey& key) const {
            size_t h = std::hash<std::string>{}(key.text);
            h ^= static_cast<size_t>(key.face) * 0x9E3779B97F4A7C15ull;
            h ^= static_cast<size_t>(key.size * 64.0f) * 0xC2B2AE3D27D4EB4Full;
            return h ^ (h >> 29);
        }
    };

    const Glyph& glyph(int face, float size, uint32_t cp);
    int pick_face(uint32_t cp) const;
    /// 优先用请求的字体；该字体没有这个字符时才按字体栈回退。
    int face_for(int face, uint32_t cp) const;
    bool load_glyph(int face, int px, uint32_t cp, Glyph& out);
    bool atlas_alloc(int w, int h, int& x, int& y);

    FT_Library library_ = nullptr;
    std::vector<FT_Face> faces_;
    /// 内存字体的字节（FreeType 不拷贝，生命周期必须由这里保证）。
    std::vector<std::vector<uint8_t>> font_buffers_;
    std::vector<uint8_t> atlas_;
    int shelf_x_ = 1;
    int shelf_y_ = 1;
    int shelf_h_ = 0;
    std::unordered_map<GlyphKey, Glyph, GlyphKeyHash> cache_;
    /// 排版 / 测量缓存：静态文案每帧复用，避免重复断行与字形查表。
    std::unordered_map<LayoutKey, TextLayout, LayoutKeyHash> layout_cache_;
    std::unordered_map<MeasureKey, float, MeasureKeyHash> measure_cache_;
    Glyph missing_;
};

/// 加载库自带的字体栈（更纱黑体三档 + Noto Symbols / Noto Emoji）。
///
/// 顺序：编进可执行文件的资源 → 可执行文件附近的 `assets/fonts/` →
/// 当前工作目录 → 编译期约定的字体目录。返回成功加入字体栈的 face 数，
/// 0 表示一个都没加载到（调用方应当放弃启动界面）。
int load_bundled_fonts(TextRenderer& text);

}  // namespace aether
