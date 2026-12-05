#include "ui/color_button.h"

#include <algorithm>

namespace aether {

void ColorButton::measure(const Theme& theme, float s) {
    (void)theme;
    const float px = size * s;
    rect.w = px;
    rect.h = px;
}

void ColorButton::place(float x, float y) {
    rect.x = x;
    rect.y = y;
}

bool ColorButton::hit_test(float x, float y) const {
    if (disabled || !rect.contains(x, y)) {
        return false;
    }
    if (shape != ColorButtonShape::Circle) {
        return true;
    }
    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;
    const float r = std::min(rect.w, rect.h) * 0.5f;
    const float dx = x - cx;
    const float dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

void ColorButton::draw(const Context& ctx) const {
    Painter& painter = ctx.painter;
    const Theme& theme = ctx.theme;
    const float s = ctx.s;

    const float cx = rect.x + rect.w * 0.5f;
    const float cy = rect.y + rect.h * 0.5f;
    const float outer = std::min(rect.w, rect.h) * 0.5f;

    // 选中 / 悬停都在外沿留出一圈，色块本身不缩小太多。
    const float ring = (selected || hovered) ? 2.0f * s : 0.0f;
    if (selected) {
        painter.fill_circle(cx, cy, outer, disabled ? theme.control_fill_disabled
                                                    : theme.accent_fill_default);
    } else if (hovered) {
        painter.fill_circle(cx, cy, outer, theme.subtle_fill_secondary);
    }

    const float inner = std::max(outer - ring, 1.0f);
    Rect box{cx - inner, cy - inner, inner * 2.0f, inner * 2.0f};
    float radius = 0.0f;
    switch (shape) {
        case ColorButtonShape::Circle:
            radius = inner;
            break;
        case ColorButtonShape::RoundedRect:
            radius = std::min(corner_radius * s, inner);
            break;
        case ColorButtonShape::Rect:
            radius = 0.0f;
            break;
    }

    const float stroke = theme.stroke_thickness * s;
    const Color fill = disabled ? with_alpha(color, 0.4f) : color;
    // 先铺一圈描边色再盖住内部：浅色色块在浅色背景上也有轮廓。
    painter.fill_round_rect(box, radius, theme.control_stroke_default);
    painter.fill_round_rect(box.inset(stroke), std::max(radius - stroke, 0.0f), fill);
}

bool ColorButton::handle_event(const Event& event, const UiContext& ui) {
    (void)ui;
    switch (event.type) {
        case Event::Type::MouseMove: {
            if (disabled) {
                return false;
            }
            const bool inside = pressed || hit_test(event.x, event.y);
            if (inside != hovered) {
                hovered = inside;
            }
            return false;
        }
        case Event::Type::MouseDown: {
            if (event.key != 1 || !hit_test(event.x, event.y)) {
                return false;
            }
            pressed = true;
            hovered = true;
            return true;
        }
        case Event::Type::MouseUp: {
            if (event.key != 1 || !pressed) {
                return false;
            }
            pressed = false;
            const bool inside = hit_test(event.x, event.y);
            hovered = inside;
            if (inside && on_click) {
                on_click();
            }
            return true;
        }
        default:
            return false;
    }
}

}  // namespace aether
