//! 绘制指令层：把「圆角矩形 / 描边 / 阴影 / 文本」翻译成覆盖率蒙版 + 预乘合成。
//!
//! 所有坐标都是像素坐标；缩放由调用方负责（`scale` 在布局层统一乘好）。

#pragma once

#include <cstdint>
#include <unordered_map>

#include "gfx/geometry.h"
#include "gfx/raster.h"
#include "gfx/surface.h"

namespace aether {

class Painter {
public:
    explicit Painter(Surface& target);

    Surface& target() { return target_; }

    void set_clip(Recti clip);
    Recti clip() const { return clip_; }

    void fill_rect(Rect r, Color c);
    void fill_round_rect(Rect r, float radius, Color c);
    void fill_circle(float cx, float cy, float radius, Color c);
    void stroke_round_rect(Rect r, float radius, float width, Color c);
    /// 直线段（带端帽），用于标题栏按钮的小图标。
    void stroke_line(float x0, float y0, float x1, float y1, float width, Color c);

    /// 径向渐隐色晕（模拟 Mica 对壁纸的低频采样）。
    void fill_radial_glow(float cx, float cy, float radius, Color c);

    /// Fluent 软阴影：圆角矩形蒙版 + 盒式模糊 + 偏移合成。
    void draw_shadow(Rect r, float radius, Color c, float sigma, float dx, float dy);

    /// 蒙版填充（覆盖率来自 [#Mask]）。
    void fill_mask(const Mask& mask, Color c);

    /// 直接填充任意路径（图标等复杂形状），非零环绕规则。
    void fill_path(const Path& path, Color c);

    /// 圆角矩形填充，但只在 `clip_rect` 覆盖的范围内生效（用于高亮条被圆角裁剪）。
    void fill_round_rect_clip(Rect r, float radius, Rect clip_rect, Color c);

    /// 单通道 alpha 位图叠加（字形、图标蒙版）。
    void blit_alpha(int x, int y, const uint8_t* src, int w, int h, int stride, Color c);

    /// 预乘 ARGB 位图按 src-over 合成（多色图层，如画板离屏层）。
    void blit_premultiplied(int x, int y, const uint32_t* src, int w, int h, int stride);

private:
    /// 阴影蒙版缓存的键：几何量化到 1/4 或 1/16 像素，避免浮点抖动导致缓存失效。
    struct ShadowKey {
        int region_x = 0;
        int region_y = 0;
        int region_w = 0;
        int region_h = 0;
        int rect_x = 0;
        int rect_y = 0;
        int rect_w = 0;
        int rect_h = 0;
        int radius_q = 0;
        int sigma_q = 0;
        int dx_q = 0;
        int dy_q = 0;

        bool operator==(const ShadowKey& other) const {
            return region_x == other.region_x && region_y == other.region_y &&
                   region_w == other.region_w && region_h == other.region_h &&
                   rect_x == other.rect_x && rect_y == other.rect_y &&
                   rect_w == other.rect_w && rect_h == other.rect_h &&
                   radius_q == other.radius_q && sigma_q == other.sigma_q && dx_q == other.dx_q &&
                   dy_q == other.dy_q;
        }
    };

    struct ShadowKeyHash {
        size_t operator()(const ShadowKey& key) const {
            size_t h = static_cast<size_t>(key.region_x) * 0x9E3779B97F4A7C15ull;
            const int values[] = {key.region_y, key.region_w,     key.region_h, key.rect_x,
                                  key.rect_y,   key.rect_w,       key.rect_h,   key.radius_q,
                                  key.sigma_q,  key.dx_q,         key.dy_q};
            for (int value : values) {
                h = (h ^ static_cast<size_t>(value)) * 0xC2B2AE3D27D4EB4Full;
                h ^= h >> 29;
            }
            return h;
        }
    };

    /// 阴影缓存上限：静态页里阴影数量有限，超出直接清空。
    static constexpr size_t kShadowCacheLimit = 32;
    /// 缓存跨帧复用（Painter 每帧新建），键里已含裁剪后的区域，命中即安全。
    static std::unordered_map<ShadowKey, Mask, ShadowKeyHash> shadow_cache_;

    Surface& target_;
    Recti clip_;
    Path path_;
    Rasterizer rasterizer_;
    Mask mask_;
};

}  // namespace aether
