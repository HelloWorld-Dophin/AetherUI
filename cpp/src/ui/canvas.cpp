#include "ui/canvas.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

/// 离屏层超采样倍率：2 倍 → 降采样后边缘有 4 级灰度，肉眼基本看不到阶梯。
constexpr int kSuper = 2;

/// 相邻采样点的最小间距（逻辑点），避免折线过密白费光栅。
constexpr float kMinStep = 1.5f;

/// 把以 (cx, cy) 为圆心、半径 r 的圆内像素清零（橡皮用，硬边；降采样后自然抗锯齿）。
void erase_disc(uint32_t* pixels, int w, int h, float cx, float cy, float r) {
    const int x0 = std::max(0, static_cast<int>(std::floor(cx - r)));
    const int y0 = std::max(0, static_cast<int>(std::floor(cy - r)));
    const int x1 = std::min(w, static_cast<int>(std::ceil(cx + r)) + 1);
    const int y1 = std::min(h, static_cast<int>(std::ceil(cy + r)) + 1);
    const float r2 = r * r;
    for (int y = y0; y < y1; ++y) {
        const float dy = static_cast<float>(y) + 0.5f - cy;
        uint32_t* row = pixels + static_cast<size_t>(y) * w;
        for (int x = x0; x < x1; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - cx;
            if (dx * dx + dy * dy <= r2) {
                row[x] = 0;
            }
        }
    }
}

/// Chaikin 切角细分：每个子段取 3/4 与 1/4 两点，一来一去点位翻倍。
std::vector<Point> chaikin(const std::vector<Point>& in) {
    if (in.size() < 3) {
        return in;
    }
    std::vector<Point> out;
    out.reserve(in.size() * 2);
    out.push_back(in.front());
    for (size_t i = 0; i + 1 < in.size(); ++i) {
        const Point& a = in[i];
        const Point& b = in[i + 1];
        out.push_back(Point{a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f});
        out.push_back(Point{a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f});
    }
    out.push_back(in.back());
    return out;
}

/// 沿 a→b 等距打圆盘：间隔取半径的 40%，圆盘互相重叠，笔迹连续且边缘圆润。
void stamp_line(Painter& painter, float ax, float ay, float bx, float by, float radius, Color color) {
    const float dx = bx - ax;
    const float dy = by - ay;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float step = std::max(radius * 0.4f, 0.8f);
    const int count = std::max(1, static_cast<int>(std::ceil(len / step)));
    for (int i = 1; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        painter.fill_circle(ax + dx * t, ay + dy * t, radius, color);
    }
}

void stamp_erase(uint32_t* pixels, int w, int h, float ax, float ay, float bx, float by,
                 float radius) {
    const float dx = bx - ax;
    const float dy = by - ay;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float step = std::max(radius * 0.4f, 0.8f);
    const int count = std::max(1, static_cast<int>(std::ceil(len / step)));
    for (int i = 1; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        erase_disc(pixels, w, h, ax + dx * t, ay + dy * t, radius);
    }
}

}  // namespace

void Canvas::clear() {
    strokes_.clear();
    drawing_ = false;
    std::fill(layer_.begin(), layer_.end(), 0u);
    layer_dirty_ = true;
}

void Canvas::undo() {
    if (!strokes_.empty()) {
        strokes_.pop_back();
        layer_scale_ = 0.0f;  // 强制下一帧重建
    }
}

void Canvas::rebuild(float s) const {
    layer_w_ = std::max(1, static_cast<int>(std::ceil(rect.w)) * kSuper);
    layer_h_ = std::max(1, static_cast<int>(std::ceil(rect.h)) * kSuper);
    layer_.assign(static_cast<size_t>(layer_w_) * static_cast<size_t>(layer_h_), 0u);
    layer_scale_ = s;
    for (const Stroke& stroke : strokes_) {
        replay(stroke, s);
    }
    layer_dirty_ = true;
}

void Canvas::replay_segment(const Stroke& stroke, size_t from, float s) const {
    if (from == 0 || from >= stroke.points.size()) {
        return;
    }
    const Point& a = stroke.points[from - 1];
    const Point& b = stroke.points[from];
    const float ax = a.x * static_cast<float>(layer_w_);
    const float ay = a.y * static_cast<float>(layer_h_);
    const float bx = b.x * static_cast<float>(layer_w_);
    const float by = b.y * static_cast<float>(layer_h_);
    const float radius = std::max(stroke.width * s * kSuper * 0.5f, 0.8f);

    if (stroke.eraser) {
        stamp_erase(layer_.data(), layer_w_, layer_h_, ax, ay, bx, by, radius);
    } else {
        Surface surface(layer_.data(), layer_w_, layer_h_, layer_w_);
        Painter painter(surface);
        painter.fill_circle(ax, ay, radius, stroke.color);
        stamp_line(painter, ax, ay, bx, by, radius, stroke.color);
    }
    layer_dirty_ = true;
}

void Canvas::replay(const Stroke& stroke, float s) const {
    if (stroke.points.empty()) {
        return;
    }
    const float radius = std::max(stroke.width * s * kSuper * 0.5f, 0.8f);

    // 先换算到像素坐标再平滑：归一化坐标的 x/y 比例不同，直接平滑会走形。
    std::vector<Point> points;
    points.reserve(stroke.points.size());
    for (const Point& p : stroke.points) {
        points.push_back(
            Point{p.x * static_cast<float>(layer_w_), p.y * static_cast<float>(layer_h_)});
    }
    if (points.size() >= 3) {
        points = chaikin(points);
        points = chaikin(points);
    }

    if (stroke.eraser) {
        for (size_t i = 1; i < points.size(); ++i) {
            stamp_erase(layer_.data(), layer_w_, layer_h_, points[i - 1].x, points[i - 1].y,
                        points[i].x, points[i].y, radius);
        }
        if (points.size() == 1) {
            erase_disc(layer_.data(), layer_w_, layer_h_, points[0].x, points[0].y, radius);
        }
        return;
    }

    Surface surface(layer_.data(), layer_w_, layer_h_, layer_w_);
    Painter painter(surface);
    painter.fill_circle(points[0].x, points[0].y, radius, stroke.color);
    for (size_t i = 1; i < points.size(); ++i) {
        stamp_line(painter, points[i - 1].x, points[i - 1].y, points[i].x, points[i].y, radius,
                   stroke.color);
    }
}

void Canvas::refresh_display() const {
    const int w = layer_w_ / kSuper;
    const int h = layer_h_ / kSuper;
    if (w <= 0 || h <= 0) {
        display_.clear();
        return;
    }
    display_.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0u);
    for (int y = 0; y < h; ++y) {
        const uint32_t* r0 = layer_.data() + static_cast<size_t>(y * kSuper) * layer_w_;
        const uint32_t* r1 = r0 + layer_w_;
        uint32_t* dst = display_.data() + static_cast<size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            // 预乘空间线性可加，四个子像素取平均即可。
            const uint32_t p0 = r0[x * kSuper];
            const uint32_t p1 = r0[x * kSuper + 1];
            const uint32_t p2 = r1[x * kSuper];
            const uint32_t p3 = r1[x * kSuper + 1];
            const auto avg = [&](int shift) {
                const uint32_t s = ((p0 >> shift) & 0xFFu) + ((p1 >> shift) & 0xFFu) +
                                   ((p2 >> shift) & 0xFFu) + ((p3 >> shift) & 0xFFu);
                return (s + 2u) / 4u;
            };
            dst[x] = (avg(24) << 24) | (avg(16) << 16) | (avg(8) << 8) | avg(0);
        }
    }
    layer_dirty_ = false;
}

bool Canvas::handle_event(const Event& event, const UiContext& ui) {
    switch (event.type) {
        case Event::Type::MouseDown: {
            if (event.key != 1 || !hit_test(event.x, event.y)) {
                return false;
            }
            if (rect.w <= 0.0f || rect.h <= 0.0f) {
                return false;
            }
            // 落笔即确保离屏层与当前尺寸一致。
            if (layer_w_ != static_cast<int>(std::ceil(rect.w)) * kSuper ||
                layer_h_ != static_cast<int>(std::ceil(rect.h)) * kSuper ||
                std::abs(layer_scale_ - ui.s) > 0.001f) {
                rebuild(ui.s);
            }
            Stroke stroke;
            stroke.color = brush_.a > 0.0f ? brush_ : ui.theme.accent_fill_default;
            stroke.width = brush_width_;
            stroke.eraser = eraser_;
            stroke.points.push_back(Point{(event.x - rect.x) / rect.w, (event.y - rect.y) / rect.h});
            strokes_.push_back(std::move(stroke));
            replay(strokes_.back(), ui.s);
            layer_dirty_ = true;
            drawing_ = true;
            return true;
        }
        case Event::Type::MouseMove: {
            if (!drawing_ || strokes_.empty()) {
                return false;
            }
            Stroke& stroke = strokes_.back();
            const Point& last = stroke.points.back();
            const float last_x = rect.x + last.x * rect.w;
            const float last_y = rect.y + last.y * rect.h;
            const float dx = event.x - last_x;
            const float dy = event.y - last_y;
            const float min_step = kMinStep * ui.s;
            if (dx * dx + dy * dy < min_step * min_step) {
                return true;
            }
            stroke.points.push_back(Point{(event.x - rect.x) / rect.w, (event.y - rect.y) / rect.h});
            replay_segment(stroke, stroke.points.size() - 1, ui.s);
            return true;
        }
        case Event::Type::MouseUp: {
            if (event.key != 1 || !drawing_) {
                return false;
            }
            drawing_ = false;
            // 松开后整条重放一次：平滑需要后续采样点，拖动过程中只能按原样画。
            layer_scale_ = 0.0f;
            return true;
        }
        default:
            return false;
    }
}

void Canvas::draw(const Context& ctx) const {
    Painter& painter = ctx.painter;
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const float r = radius * s;

    const int need_w = std::max(1, static_cast<int>(std::ceil(rect.w))) * kSuper;
    const int need_h = std::max(1, static_cast<int>(std::ceil(rect.h))) * kSuper;
    if (layer_w_ != need_w || layer_h_ != need_h || std::abs(layer_scale_ - s) > 0.001f) {
        rebuild(s);
    }
    if (layer_dirty_) {
        refresh_display();
    }

    painter.fill_round_rect(rect, r, theme.card_background);

    if (!display_.empty()) {
        const int origin_x = static_cast<int>(std::floor(rect.x));
        const int origin_y = static_cast<int>(std::floor(rect.y));
        const int w = layer_w_ / kSuper;
        const int h = layer_h_ / kSuper;
        const Recti saved = painter.clip();
        painter.set_clip(intersect(saved, cover(rect)));
        painter.blit_premultiplied(origin_x, origin_y, display_.data(), w, h, w);
        painter.set_clip(saved);
    }

    painter.stroke_round_rect(rect, r, theme.stroke_thickness * s, theme.card_stroke_default);
}

}  // namespace aether
