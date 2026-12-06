#include "ui/radio_button.h"

#include <algorithm>
#include <cmath>

#include <SDL3/SDL.h>

namespace aether {
namespace {

// 尺寸（逻辑点），圆环直径与滑块手柄一致。
constexpr float kDiameter = 20.0f;
/// 内孔半径：静止 / 悬停 / 按下（与 ui/slider.cpp 的手柄圆点相同）。
/// 选中时环厚 = 半径 10 - 内孔半径，所以静止 4、悬停 3、按下 5。
constexpr float kInnerRest = 6.0f;
constexpr float kInnerHover = 7.0f;
constexpr float kInnerPressed = 5.0f;
/// 未选中：中性细环，环厚 1。
constexpr float kInnerUnchecked = 9.0f;
/// 悬停底衬圆的半径（比圆环大一圈）。
constexpr float kHoverRadius = 14.0f;
constexpr float kLabelGap = 12.0f;
constexpr float kMinHeight = 40.0f;
constexpr float kDotDuration = 0.2f;
constexpr float kHoverDuration = 0.18f;
constexpr float kDisabledOpacity = 0.55f;
constexpr CubicBezier kDotCurve{0.32f, 1.28f, 0.36f, 1.0f};

Color dim(Color c, float factor) { return with_alpha(c, c.a * factor); }

}  // namespace

void RadioButton::set_default_checked(bool value) {
    checked = value;
    dot.snap(value ? kInnerRest : kInnerUnchecked);
    grow.snap(value ? 1.0f : 0.0f);
    hover.snap(0.0f);
    hovered = false;
    pressed = false;
}

void RadioButton::set_checked(bool value, double now) {
    if (checked == value) {
        return;
    }
    checked = value;
    grow.retarget(checked ? 1.0f : 0.0f, now, kDotDuration, kDotCurve);
    refresh_dot(now);
}

void RadioButton::refresh_dot(double now) {
    // 内孔半径：选中时按悬停 / 按下补间，未选中保持细环。
    float inner = kInnerUnchecked;
    if (checked) {
        inner = pressed ? kInnerPressed : (hovered ? kInnerHover : kInnerRest);
    }
    dot.retarget(inner, now, kDotDuration, kDotCurve);
}

void RadioButton::measure(TextRenderer& text, const Theme& theme, float s) {
    rect.h = std::max(kMinHeight * s, theme.body.line_height * s);
    rect.w = kDiameter * s;
    if (!label.empty()) {
        rect.w += kLabelGap * s + text_width(text, label.c_str(), kFaceRegular, theme.body.size * s);
    }
}

void RadioButton::place(float x, float y, float s) {
    rect.x = x;
    rect.y = y;
    const float d = kDiameter * s;
    circle = Rect{x, y + (rect.h - d) * 0.5f, d, d};
}

bool RadioButton::animating(double now) const {
    return dot.running(now, kDotDuration) || grow.running(now, kDotDuration) ||
           hover.running(now, kHoverDuration);
}

void RadioButton::set_focus(bool value) {
    focused = value;
    if (!value) {
        focus_visible = false;
    }
}

void RadioButton::select(double now) {
    if (disabled) {
        return;
    }
    if (!checked) {
        checked = true;
        grow.retarget(1.0f, now, kDotDuration, kDotCurve);
    }
    refresh_dot(now);
    if (on_select) {
        on_select();
    }
}

bool RadioButton::handle_event(const Event& event, const UiContext& ui) {
    switch (event.type) {
        case Event::Type::MouseMove: {
            if (disabled) {
                return false;
            }
            const bool inside = rect.contains(event.x, event.y);
            if (inside != hovered) {
                hovered = inside;
                hover.retarget(inside ? 1.0f : 0.0f, ui.now, kHoverDuration, ui.theme.easing);
                refresh_dot(ui.now);
            }
            return false;
        }
        case Event::Type::MouseDown:
            if (event.key != 1 || !hit_test(event.x, event.y)) {
                return false;
            }
            focus_visible = false;
            pressed = true;
            hovered = true;
            refresh_dot(ui.now);
            return true;
        case Event::Type::MouseUp:
            if (event.key != 1 || !pressed) {
                return false;
            }
            pressed = false;
            refresh_dot(ui.now);
            if (hit_test(event.x, event.y)) {
                select(ui.now);
            }
            return true;
        case Event::Type::KeyDown:
            if (!focused || disabled) {
                return false;
            }
            if (event.key == SDLK_SPACE || event.key == SDLK_RETURN || event.key == SDLK_KP_ENTER) {
                focus_visible = true;
                select(ui.now);
                return true;
            }
            return false;
        default:
            return false;
    }
}

void RadioButton::draw(const Context& ctx) const {
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const double now = ctx.now;
    Painter& painter = ctx.painter;

    const float opacity = disabled ? kDisabledOpacity : 1.0f;
    const float cx = circle.x + circle.w * 0.5f;
    const float cy = circle.y + circle.h * 0.5f;
    const float outer = kDiameter * 0.5f * s;

    // 悬停底衬：很浅的一层灰，进入 / 离开时淡入淡出。
    const float hover_value = hover.value(now, kHoverDuration, theme.easing);
    if (hover_value > 0.01f) {
        painter.fill_circle(cx, cy, kHoverRadius * s,
                            dim(theme.subtle_fill_secondary,
                                theme.subtle_fill_secondary.a * hover_value));
    }

    // 未选中的中性细环；选中的强调色环由 `grow` 从中心「从小放大」。
    const Color rest_ring =
        disabled ? theme.control_stroke_disabled : theme.control_stroke_default;
    if (!checked) {
        Path rest_path;
        rest_path.add_circle(cx, cy, outer, false);
        rest_path.add_circle(cx, cy, std::max(outer - 1.0f * s, 0.5f * s), true);
        painter.fill_path(rest_path, dim(rest_ring, opacity));
    }

    const float scale = std::clamp(grow.value(now, kDotDuration, kDotCurve), 0.0f, 1.0f);
    if (scale > 0.001f) {
        // 环厚由内孔半径补间决定（与滑块圆点同一套 6 / 7 / 5）。
        const float inner = dot.value(now, kDotDuration, kDotCurve) * s * scale;
        const float r_outer = outer * scale;
        const Color ring = disabled ? theme.control_stroke_disabled : theme.accent_fill_default;
        Path ring_path;
        ring_path.add_circle(cx, cy, r_outer, false);
        ring_path.add_circle(cx, cy, std::clamp(inner, 0.0f, std::max(r_outer - 0.5f * s, 0.0f)),
                             true);
        painter.fill_path(ring_path, dim(ring, opacity));
    }

    if (!label.empty()) {
        const float line_h = theme.body.line_height * s;
        draw_text(painter, ctx.text, label.c_str(), kFaceRegular, theme.body.size * s, line_h,
                  circle.right() + kLabelGap * s, rect.y + (rect.h - line_h) * 0.5f,
                  disabled ? theme.text_disabled : theme.text_primary);
    }

    // 键盘焦点：只有用键盘操作过才画。
    if (focused && focus_visible) {
        const Rect focus{rect.x - 6.0f * s, rect.y + (rect.h - 32.0f * s) * 0.5f,
                         rect.w + 12.0f * s, 32.0f * s};
        painter.stroke_round_rect(focus, theme.radius_small * s, theme.focus_thickness * s,
                                  theme.focus_stroke_outer);
    }
}

}  // namespace aether
