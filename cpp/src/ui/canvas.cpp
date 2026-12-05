#include "ui/canvas.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

/// 相邻采样点的最小间距（逻辑点），避免折线过密白费光栅。
constexpr float kMinStep = 1.5f;

/// 把以 (cx, cy) 为圆心、半径 r 的圆内像素清零（橡皮用，硬边）。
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

/// 沿线段按圆盘擦除。
void erase_segment(uint32_t* pixels, int w, int h, float x0, float y0, float x1, float y1,
                   float r) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float step = std::max(r * 0.5f, 1.0f);
    const int count = std::max(1, static_cast<int>(std::ceil(len / step)));
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        erase_disc(pixels, w, h, x0 + dx * t, y0 + dy * t, r);
    }
}

}  // namespace

void Canvas::clear() {
    strokes_.clear();
    drawing_ = false;
    std::fill(layer_.begin(), layer_.end(), 0u);
}

void Canvas::undo() {
    if (!strokes_.empty()) {
        strokes_.pop_back();
        layer_scale_ = 0.0f;  // 强制下一帧重建
    }
}

void Canvas::rebuild(float s) const {
    const int w = std::max(1, static_cast<int>(std::ceil(rect.w)));
    const int h = std::max(1, static_cast<int>(std::ceil(rect.h)));
    layer_.assign(static_cast<size_t>(w) * static_cast<size_t>(h), 0u);
    layer_w_ = w;
    layer_h_ = h;
    layer_scale_ = s;
    for (const Stroke& stroke : strokes_) {
        replay(stroke, s);
    }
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
    const float width = std::max(stroke.width * s, 1.0f);

    if (stroke.eraser) {
        erase_segment(layer_.data(), layer_w_, layer_h_, ax, ay, bx, by, width * 0.5f);
        return;
    }
    Surface surface(layer_.data(), layer_w_, layer_h_, layer_w_);
    Painter painter(surface);
    painter.stroke_line(ax, ay, bx, by, width, stroke.color);
}

void Canvas::replay(const Stroke& stroke, float s) const {
    if (stroke.points.empty()) {
        return;
    }
    const float width = std::max(stroke.width * s, 1.0f);
    const Point& p = stroke.points[0];
    const float px = p.x * static_cast<float>(layer_w_);
    const float py = p.y * static_cast<float>(layer_h_);

    if (stroke.points.size() == 1) {
        if (stroke.eraser) {
            erase_disc(layer_.data(), layer_w_, layer_h_, px, py, width * 0.5f);
        } else {
            Surface surface(layer_.data(), layer_w_, layer_h_, layer_w_);
            Painter painter(surface);
            painter.fill_circle(px, py, width * 0.5f, stroke.color);
        }
        return;
    }
    for (size_t i = 1; i < stroke.points.size(); ++i) {
        replay_segment(stroke, i, s);
    }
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
            if (layer_w_ != static_cast<int>(std::ceil(rect.w)) ||
                layer_h_ != static_cast<int>(std::ceil(rect.h)) ||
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

    const int w = std::max(1, static_cast<int>(std::ceil(rect.w)));
    const int h = std::max(1, static_cast<int>(std::ceil(rect.h)));
    if (layer_w_ != w || layer_h_ != h || std::abs(layer_scale_ - s) > 0.001f) {
        rebuild(s);
    }

    painter.fill_round_rect(rect, r, theme.card_background);

    const int origin_x = static_cast<int>(std::floor(rect.x));
    const int origin_y = static_cast<int>(std::floor(rect.y));
    const Recti saved = painter.clip();
    painter.set_clip(intersect(saved, cover(rect)));
    painter.blit_premultiplied(origin_x, origin_y, layer_.data(), layer_w_, layer_h_, layer_w_);
    painter.set_clip(saved);

    painter.stroke_round_rect(rect, r, theme.stroke_thickness * s, theme.card_stroke_default);
}

}  // namespace aether
