#include "ui/check_box.h"

#include <algorithm>
#include <cmath>

#include <SDL3/SDL.h>

namespace aether {
namespace {

// 尺寸（逻辑点）：与 WinUI 3 一致，方框 20、圆角 4、边框 1、对勾线宽 2。
constexpr float kBoxSize = 20.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kMarkWidth = 2.0f;
constexpr float kLabelGap = 12.0f;
constexpr float kMinHeight = 40.0f;
/// 时长（秒）：填充 / 标记 / 悬停。
constexpr float kFillDuration = 0.16f;
constexpr float kMarkDuration = 0.18f;
constexpr float kHoverDuration = 0.15f;
constexpr float kDisabledOpacity = 0.55f;

Color dim(Color c, float factor) { return with_alpha(c, c.a * factor); }

/// 把方框内的归一化坐标映射成实际坐标（用于对勾 / 横杠）。
float map_x(const Rect& box, float t) { return box.x + box.w * t; }
float map_y(const Rect& box, float t) { return box.y + box.h * t; }

}  // namespace

void CheckBox::set_default_state(CheckState next) {
    state = next;
    const float filled = state == CheckState::Unchecked ? 0.0f : 1.0f;
    fill.snap(filled);
    mark.snap(filled);
    hover.snap(0.0f);
    press.snap(0.0f);
    hovered = false;
    pressed = false;
}

void CheckBox::set_state(CheckState next, double now) {
    if (next == state) {
        return;
    }
    state = next;
    const bool filled = state != CheckState::Unchecked;
    fill.retarget(filled ? 1.0f : 0.0f, now, kFillDuration, CubicBezier::standard());
    mark.retarget(filled ? 1.0f : 0.0f, now, kMarkDuration, CubicBezier::standard());
}

void CheckBox::measure(TextRenderer& text, const Theme& theme, float s) {
    rect.h = std::max(kMinHeight * s, theme.body.line_height * s);
    rect.w = kBoxSize * s;
    if (!label.empty()) {
        rect.w += kLabelGap * s + text_width(text, label.c_str(), kFaceRegular, theme.body.size * s);
    }
}

void CheckBox::place(float x, float y, float s) {
    rect.x = x;
    rect.y = y;
    const float d = kBoxSize * s;
    box = Rect{x, y + (rect.h - d) * 0.5f, d, d};
}

bool CheckBox::animating(double now) const {
    return fill.running(now, kFillDuration) || mark.running(now, kMarkDuration) ||
           hover.running(now, kHoverDuration) || press.running(now, kHoverDuration);
}

void CheckBox::set_focus(bool value) {
    focused = value;
    if (!value) {
        focus_visible = false;
    }
}

void CheckBox::advance(double now) {
    if (disabled) {
        return;
    }
    CheckState next = CheckState::Unchecked;
    if (three_state) {
        switch (state) {
            case CheckState::Unchecked:
                next = CheckState::Checked;
                break;
            case CheckState::Checked:
                next = CheckState::Indeterminate;
                break;
            default:
                next = CheckState::Unchecked;
                break;
        }
    } else {
        next = state == CheckState::Checked ? CheckState::Unchecked : CheckState::Checked;
    }
    set_state(next, now);
    if (on_change) {
        on_change(state);
    }
}

bool CheckBox::handle_event(const Event& event, const UiContext& ui) {
    switch (event.type) {
        case Event::Type::MouseMove: {
            if (disabled) {
                return false;
            }
            const bool inside = rect.contains(event.x, event.y);
            if (inside != hovered) {
                hovered = inside;
                hover.retarget(inside ? 1.0f : 0.0f, ui.now, kHoverDuration, ui.theme.easing);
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
            press.retarget(1.0f, ui.now, kHoverDuration, ui.theme.easing);
            return true;
        case Event::Type::MouseUp:
            if (event.key != 1 || !pressed) {
                return false;
            }
            pressed = false;
            press.retarget(0.0f, ui.now, kHoverDuration, ui.theme.easing);
            if (hit_test(event.x, event.y)) {
                advance(ui.now);
            }
            return true;
        case Event::Type::KeyDown:
            if (!focused || disabled) {
                return false;
            }
            if (event.key == SDLK_SPACE || event.key == SDLK_RETURN || event.key == SDLK_KP_ENTER) {
                focus_visible = true;
                advance(ui.now);
                return true;
            }
            return false;
        default:
            return false;
    }
}

void CheckBox::draw(const Context& ctx) const {
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const double now = ctx.now;
    Painter& painter = ctx.painter;

    const float opacity = disabled ? kDisabledOpacity : 1.0f;
    const float radius = theme.radius_small * s;
    const float fill_t = std::clamp(fill.value(now, kFillDuration, theme.easing), 0.0f, 1.0f);
    const float mark_t = std::clamp(mark.value(now, kMarkDuration, theme.easing), 0.0f, 1.0f);
    const float hover_t = hover.value(now, kHoverDuration, theme.easing);
    const float press_t = press.value(now, kHoverDuration, theme.easing);
    const bool filled = state != CheckState::Unchecked;

    // 未勾选：悬停 / 按下是很浅的一层灰，随强调填充淡出。
    if (!filled && (hover_t > 0.01f || press_t > 0.01f)) {
        const float amount = std::max(hover_t, press_t) * (1.0f - fill_t);
        const Color tint = press_t > hover_t ? theme.subtle_fill_tertiary : theme.subtle_fill_secondary;
        painter.fill_round_rect(box, radius, dim(tint, amount * opacity));
    }

    // 勾选：方框填充强调色，悬停 / 按下再叠一层更浅 / 更深的强调色。
    if (fill_t > 0.001f) {
        const Color base = disabled ? theme.control_stroke_secondary : theme.accent_fill_default;
        painter.fill_round_rect(box, radius, dim(base, fill_t * opacity));
        if (!disabled && hover_t > 0.01f) {
            const Color over = theme.accent_fill_secondary;
            painter.fill_round_rect(box, radius, dim(over, hover_t * fill_t * opacity));
        }
        if (!disabled && press_t > 0.01f) {
            const Color over = theme.accent_fill_tertiary;
            painter.fill_round_rect(box, radius, dim(over, press_t * fill_t * opacity));
        }
    }

    // 边框：未勾选时的中性描边，勾选过程中淡出。
    const float border_t = 1.0f - fill_t;
    if (border_t > 0.01f) {
        const Color stroke = theme.control_stroke_secondary;
        painter.stroke_round_rect(box, radius, kStrokeWidth * s, dim(stroke, border_t * opacity));
    }

    // 对勾 / 横杠：从中心略微放大淡入。
    if (mark_t > 0.01f) {
        const Color mark_color = dim(theme.text_on_accent, mark_t * opacity);
        const float lw = kMarkWidth * s;
        const float cx = box.center_x();
        const float cy = box.center_y();
        const float grow = 0.7f + 0.3f * mark_t;
        auto px = [&](float t) { return cx + (map_x(box, t) - cx) * grow; };
        auto py = [&](float t) { return cy + (map_y(box, t) - cy) * grow; };
        if (state == CheckState::Indeterminate) {
            painter.stroke_line(px(0.28f), py(0.5f), px(0.72f), py(0.5f), lw, mark_color);
        } else {
            painter.stroke_line(px(0.26f), py(0.53f), px(0.43f), py(0.69f), lw, mark_color);
            painter.stroke_line(px(0.43f), py(0.69f), px(0.74f), py(0.37f), lw, mark_color);
        }
    }

    if (!label.empty()) {
        const float line_h = theme.body.line_height * s;
        draw_text(painter, ctx.text, label.c_str(), kFaceRegular, theme.body.size * s, line_h,
                  box.right() + kLabelGap * s, rect.y + (rect.h - line_h) * 0.5f,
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
