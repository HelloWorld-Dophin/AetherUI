#include "ui/canvas.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

constexpr float kPaletteDot = 20.0f;
constexpr float kPaletteGap = 8.0f;
constexpr float kPaletteInset = 8.0f;
constexpr float kPaletteMargin = 12.0f;
/// 相邻采样点的最小间距（逻辑点），避免折线过密白费光栅。
constexpr float kMinStep = 1.5f;

}  // namespace

Rect Canvas::palette_rect(float s) const {
    if (palette.empty()) {
        return Rect{};
    }
    const float dot = kPaletteDot * s;
    const float gap = kPaletteGap * s;
    const float inset = kPaletteInset * s;
    const auto count = static_cast<float>(palette.size());
    const float w = count * dot + (count - 1.0f) * gap + inset * 2.0f;
    const float h = dot + inset * 2.0f;
    const float margin = kPaletteMargin * s;
    return Rect{rect.right() - w - margin, rect.y + margin, w, h};
}

Rect Canvas::palette_item(int index, float s) const {
    const Rect box = palette_rect(s);
    const float dot = kPaletteDot * s;
    const float step = dot + kPaletteGap * s;
    return Rect{box.x + kPaletteInset * s + static_cast<float>(index) * step,
                box.y + kPaletteInset * s, dot, dot};
}

void Canvas::undo() {
    if (!strokes_.empty()) {
        strokes_.pop_back();
    }
}

bool Canvas::handle_event(const Event& event, const UiContext& ui) {
    switch (event.type) {
        case Event::Type::MouseDown: {
            if (event.key != 1 || !hit_test(event.x, event.y)) {
                return false;
            }
            // 先判调色板：命中就只换色，不落笔。
            if (!palette.empty() && palette_rect(ui.s).contains(event.x, event.y)) {
                for (int i = 0; i < static_cast<int>(palette.size()); ++i) {
                    if (palette_item(i, ui.s).contains(event.x, event.y)) {
                        palette_index = i;
                        brush = palette[static_cast<size_t>(i)];
                        eraser = false;
                        return true;
                    }
                }
                return true;
            }
            Stroke stroke;
            stroke.color = brush.a > 0.0f ? brush : ui.theme.accent_fill_default;
            stroke.width = brush_width;
            stroke.eraser = eraser;
            stroke.points.push_back(Point{event.x, event.y});
            strokes_.push_back(std::move(stroke));
            drawing_ = true;
            return true;
        }
        case Event::Type::MouseMove: {
            if (!drawing_ || strokes_.empty()) {
                return false;
            }
            Stroke& stroke = strokes_.back();
            const Point& last = stroke.points.back();
            const float dx = event.x - last.x;
            const float dy = event.y - last.y;
            const float min_step = kMinStep * ui.s;
            if (dx * dx + dy * dy < min_step * min_step) {
                return true;
            }
            stroke.points.push_back(Point{event.x, event.y});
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
    // 画布底色即卡片底色，橡皮用它覆盖笔迹。
    const Color paper = theme.card_background;

    painter.fill_round_rect(rect, r, paper);

    if (!strokes_.empty()) {
        const Recti saved = painter.clip();
        painter.set_clip(intersect(saved, cover(rect)));
        for (const Stroke& stroke : strokes_) {
            const Color color = stroke.eraser ? paper : stroke.color;
            const float width = std::max(stroke.width * s, 1.0f);
            if (stroke.points.size() == 1) {
                painter.fill_circle(stroke.points[0].x, stroke.points[0].y, width * 0.5f, color);
                continue;
            }
            for (size_t i = 1; i < stroke.points.size(); ++i) {
                painter.stroke_line(stroke.points[i - 1].x, stroke.points[i - 1].y,
                                    stroke.points[i].x, stroke.points[i].y, width, color);
            }
        }
        painter.set_clip(saved);
    }

    // 调色板浮在笔迹之上，最后画。
    if (!palette.empty()) {
        const Rect box = palette_rect(s);
        painter.fill_round_rect(box, 8.0f * s, with_alpha(theme.solid_background_base, 0.88f));
        painter.stroke_round_rect(box, 8.0f * s, theme.stroke_thickness * s,
                                  theme.card_stroke_default);
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) {
            const Rect item = palette_item(i, s);
            const float cx = item.x + item.w * 0.5f;
            const float cy = item.y + item.h * 0.5f;
            const float radius_px = item.w * 0.5f;
            if (i == palette_index) {
                painter.fill_circle(cx, cy, radius_px + 2.0f * s, theme.accent_fill_default);
            }
            painter.fill_circle(cx, cy, radius_px, palette[static_cast<size_t>(i)]);
        }
    }

    painter.stroke_round_rect(rect, r, theme.stroke_thickness * s, theme.card_stroke_default);
}

}  // namespace aether
