#include "gfx/painter.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

/// src 为预乘 8 位，cov 为 0..1 覆盖率；dst 也是预乘 8 位。
inline void blend(uint32_t& dst, uint32_t src, float cov) {
    if (cov <= 0.0f) {
        return;
    }
    const uint32_t sa8 = (src >> 24) & 0xFF;
    if (cov >= 0.999f && sa8 == 255) {
        dst = src;
        return;
    }

    // 预乘合成，全程 8 位整数（每帧要跑几十万像素，浮点除法太贵）。
    // cov 量化到 0..256，inv = 256 - alpha * cov，两边同乘 256 后右移。
    const uint32_t c = static_cast<uint32_t>(cov * 256.0f);
    if (c == 0) {
        return;
    }
    const uint32_t inv = 256u - ((sa8 * c) >> 8);
    const auto mix = [c, inv](uint32_t s8, uint32_t d8) {
        const uint32_t value = (s8 * c + d8 * inv) >> 8;
        return value > 255u ? 255u : value;
    };
    const uint32_t a = mix((src >> 24) & 0xFF, (dst >> 24) & 0xFF);
    const uint32_t r = mix((src >> 16) & 0xFF, (dst >> 16) & 0xFF);
    const uint32_t g = mix((src >> 8) & 0xFF, (dst >> 8) & 0xFF);
    const uint32_t b = mix(src & 0xFF, dst & 0xFF);
    dst = (a << 24) | (r << 16) | (g << 8) | b;
}

}  // namespace

Painter::Painter(Surface& target) : target_(target), clip_(target.bounds()) {}

std::unordered_map<Painter::ShadowKey, Mask, Painter::ShadowKeyHash> Painter::shadow_cache_;

void Painter::set_clip(Recti clip) { clip_ = intersect(clip, target_.bounds()); }

void Painter::fill_rect(Rect r, Color c) {
    const Recti area = intersect(cover(r), clip_);
    if (area.empty()) {
        return;
    }
    const uint32_t src = premultiply(c);
    for (int y = area.y; y < area.bottom(); ++y) {
        uint32_t* row = target_.row(y);
        for (int x = area.x; x < area.right(); ++x) {
            blend(row[x], src, 1.0f);
        }
    }
}

void Painter::fill_round_rect(Rect r, float radius, Color c) {
    if (r.w <= 0.0f || r.h <= 0.0f) {
        return;
    }
    path_.clear();
    path_.add_round_rect(r, radius);
    if (rasterizer_.rasterize(path_, clip_, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::fill_circle(float cx, float cy, float radius, Color c) {
    if (radius <= 0.0f) {
        return;
    }
    path_.clear();
    path_.add_circle(cx, cy, radius);
    if (rasterizer_.rasterize(path_, clip_, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::stroke_round_rect(Rect r, float radius, float width, Color c) {
    if (width <= 0.0f || r.w <= 0.0f || r.h <= 0.0f) {
        return;
    }
    // 外轮廓顺时针 + 内轮廓逆时针，非零环绕规则直接挖出环带。
    path_.clear();
    path_.add_round_rect(r, radius, false);
    path_.add_round_rect(r.inset(width), std::max(radius - width, 0.0f), true);
    if (rasterizer_.rasterize(path_, clip_, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::stroke_line(float x0, float y0, float x1, float y1, float width, Color c) {
    if (width <= 0.0f || c.a <= 0.0f) {
        return;
    }
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-4f) {
        return;
    }
    const float half = width * 0.5f;
    // 法向偏移出矩形，两端各延长半个线宽作为方端帽。
    const float nx = -dy / len * half;
    const float ny = dx / len * half;
    const float ex = dx / len * half;
    const float ey = dy / len * half;

    path_.clear();
    path_.move_to(x0 - ex + nx, y0 - ey + ny);
    path_.line_to(x1 + ex + nx, y1 + ey + ny);
    path_.line_to(x1 + ex - nx, y1 + ey - ny);
    path_.line_to(x0 - ex - nx, y0 - ey - ny);
    if (rasterizer_.rasterize(path_, clip_, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::fill_radial_glow(float cx, float cy, float radius, Color c) {
    if (radius <= 0.0f || c.a <= 0.0f) {
        return;
    }
    const Recti area = intersect(cover(Rect{cx - radius, cy - radius, radius * 2.0f, radius * 2.0f}), clip_);
    if (area.empty()) {
        return;
    }
    const uint32_t src = premultiply(c);
    const float inv_r2 = 1.0f / (radius * radius);
    for (int y = area.y; y < area.bottom(); ++y) {
        uint32_t* row = target_.row(y);
        const float dy = static_cast<float>(y) + 0.5f - cy;
        const float dy2 = dy * dy;
        for (int x = area.x; x < area.right(); ++x) {
            const float dx = static_cast<float>(x) + 0.5f - cx;
            const float d2 = (dx * dx + dy2) * inv_r2;
            if (d2 >= 1.0f) {
                continue;
            }
            // 无开方衰减：u = 1 - d²/r²，再平方一次让边缘更柔。
            const float u = 1.0f - d2;
            blend(row[x], src, u * u);
        }
    }
}

void Painter::draw_shadow(Rect r, float radius, Color c, float sigma, float dx, float dy) {
    if (sigma <= 0.0f || c.a <= 0.0f) {
        return;
    }
    const int pad = static_cast<int>(std::ceil(sigma * 3.0f)) + 2;
    const Rect shifted{r.x + dx, r.y + dy, r.w, r.h};
    const Recti region =
        intersect(cover(Rect{shifted.x - pad, shifted.y - pad, shifted.w + pad * 2.0f,
                             shifted.h + pad * 2.0f}),
                  clip_);
    if (region.empty()) {
        return;
    }

    // 静态界面上阴影几何每帧都一样：模糊结果按几何缓存，命中后只做一次着色。
    const ShadowKey key{region.x,      region.y,      region.w,     region.h,
                        shifted.x,     shifted.y,     shifted.w,    shifted.h,
                        radius * 4.0f, sigma * 16.0f, dx * 16.0f,  dy * 16.0f};
    if (const auto hit = shadow_cache_.find(key); hit != shadow_cache_.end()) {
        fill_mask(hit->second, c);
        return;
    }

    path_.clear();
    path_.add_round_rect(shifted, radius);
    if (!rasterizer_.rasterize(path_, region, mask_)) {
        return;
    }
    blur_mask(mask_, sigma);
    fill_mask(mask_, c);
    if (shadow_cache_.size() >= kShadowCacheLimit) {
        shadow_cache_.clear();
    }
    shadow_cache_.emplace(key, mask_);
}

void Painter::fill_mask(const Mask& mask, Color c) {
    if (mask.empty() || c.a <= 0.0f) {
        return;
    }
    const Recti area = intersect(Recti{mask.x0, mask.y0, mask.w, mask.h}, clip_);
    if (area.empty()) {
        return;
    }
    const uint32_t src = premultiply(c);
    for (int y = area.y; y < area.bottom(); ++y) {
        const float* mrow = mask.row(y);
        uint32_t* row = target_.row(y);
        for (int x = area.x; x < area.right(); ++x) {
            blend(row[x], src, std::min(mrow[x - mask.x0], 1.0f));
        }
    }
}

void Painter::fill_path(const Path& path, Color c) {
    if (c.a <= 0.0f || path.empty()) {
        return;
    }
    if (rasterizer_.rasterize(path, clip_, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::fill_round_rect_clip(Rect r, float radius, Rect clip_rect, Color c) {
    if (r.w <= 0.0f || r.h <= 0.0f || c.a <= 0.0f) {
        return;
    }
    const Recti region = intersect(cover(clip_rect), clip_);
    if (region.empty()) {
        return;
    }
    path_.clear();
    path_.add_round_rect(r, radius);
    if (rasterizer_.rasterize(path_, region, mask_)) {
        fill_mask(mask_, c);
    }
}

void Painter::blit_alpha(int x, int y, const uint8_t* src, int w, int h, int stride, Color c) {
    if (src == nullptr || w <= 0 || h <= 0 || c.a <= 0.0f) {
        return;
    }
    const Recti area = intersect(Recti{x, y, w, h}, clip_);
    if (area.empty()) {
        return;
    }
    const uint32_t premul = premultiply(c);
    for (int yy = area.y; yy < area.bottom(); ++yy) {
        const uint8_t* srow = src + static_cast<size_t>(yy - y) * stride;
        uint32_t* drow = target_.row(yy);
        for (int xx = area.x; xx < area.right(); ++xx) {
            const uint8_t a = srow[xx - x];
            if (a != 0) {
                blend(drow[xx], premul, static_cast<float>(a) / 255.0f);
            }
        }
    }
}

void Painter::blit_premultiplied(int x, int y, const uint32_t* src, int w, int h, int stride) {
    if (src == nullptr || w <= 0 || h <= 0) {
        return;
    }
    const Recti area = intersect(Recti{x, y, w, h}, clip_);
    if (area.empty()) {
        return;
    }
    for (int yy = area.y; yy < area.bottom(); ++yy) {
        const uint32_t* srow = src + static_cast<size_t>(yy - y) * stride;
        uint32_t* drow = target_.row(yy);
        for (int xx = area.x; xx < area.right(); ++xx) {
            const uint32_t p = srow[xx - x];
            if ((p >> 24) != 0) {
                blend(drow[xx], p, 1.0f);
            }
        }
    }
}

}  // namespace aether
