#include "ui/slider.h"

#include <algorithm>
#include <cmath>

#include <SDL3/SDL.h>

namespace aether {
namespace {

// 尺寸沿用 WinUI 3 Slider 规格（逻辑点）。
constexpr float kRowHeight = 40.0f;
constexpr float kTrackHeight = 4.0f;
constexpr float kThumbRadius = 10.0f;
/// 手柄内部强调色圆点的半径：静止 / 悬停 / 按下。
constexpr float kDotRest = 6.0f;
constexpr float kDotHover = 7.0f;
constexpr float kDotPressed = 5.0f;
constexpr float kValueGap = 16.0f;
/// 命中区域在轨道左右 / 上下方向的外扩量，指针轻微漂移不会立刻丢掉悬停态。
constexpr float kHitPadX = 12.0f;
constexpr float kHitPadY = 10.0f;
/// 点击轨道后滑块滑到目标位置的时长。
constexpr float kMoveDuration = 0.167f;
/// 键盘没有指定步进时的默认增量。
constexpr float kKeyStep = 0.05f;
/// 圆点尺寸动画：一次补间完成放大 / 缩小，带轻微过冲，比两段叠加更顺。
constexpr float kDotDuration = 0.2f;
constexpr CubicBezier kDotCurve{0.32f, 1.28f, 0.36f, 1.0f};
constexpr float kDisabledOpacity = 0.55f;

Color dim(Color c, float factor) { return with_alpha(c, c.a * factor); }

}  // namespace

void Slider::set_default_value(float v) {
    value = std::clamp(v, 0.0f, 1.0f);
    position.snap(value);
    dot.snap(kDotRest);
    hovered = false;
    pressed = false;
}

void Slider::set_value(float v, double now, const Theme& theme) {
    value = std::clamp(v, 0.0f, 1.0f);
    position.retarget(value, now, kMoveDuration, theme.easing);
}

void Slider::measure(TextRenderer& text, const Theme& theme, float s) {
    rect.h = kRowHeight * s;
    value_w_ = 0.0f;
    if (show_value) {
        value_w_ = kValueGap * s +
                   text_width(text, "100%", kFaceRegular, theme.caption.size * s);
    }
}

void Slider::place(float x, float y, float label_width, float s) {
    scale_ = s;
    const float thumb = kThumbRadius * 2.0f * s;
    rect.x = x;
    rect.y = y;
    rect.w = label_width + track_width * s + value_w_;
    track = Rect{x + label_width, y + (rect.h - thumb) * 0.5f, track_width * s, thumb};
}

bool Slider::animating(double now) const {
    return position.running(now, kMoveDuration) || dot.running(now, kDotDuration);
}

void Slider::refresh_dot(double now) {
    float radius = kDotRest;
    if (pressed) {
        radius = kDotPressed;
    } else if (hovered) {
        radius = kDotHover;
    }
    dot.retarget(radius, now, kDotDuration, kDotCurve);
}

void Slider::track_pointer(float x) {
    float next = std::clamp((x - track.x) / std::max(track.w, 1.0f), 0.0f, 1.0f);
    // 有步进时拖动过程就逐格跳，而不是松手才吸附。
    if (step > 0.0f) {
        next = std::clamp(std::round(next / step) * step, 0.0f, 1.0f);
    }
    if (next == value) {
        return;
    }
    value = next;
    position.snap(next);
    if (on_change) {
        on_change(value);
    }
}

bool Slider::hit_test(float x, float y) const {
    if (disabled) {
        return false;
    }
    const Rect area{track.x - kHitPadX * scale_, rect.y - kHitPadY * scale_,
                    track.w + kHitPadX * 2.0f * scale_, rect.h + kHitPadY * 2.0f * scale_};
    return area.contains(x, y);
}

void Slider::set_focus(bool value) {
    focused_ = value;
    if (!value) {
        focus_visible_ = false;
    }
}

bool Slider::handle_key(const Event& event, const UiContext& ui) {
    const float move = step > 0.0f ? step : kKeyStep;
    float target = value;
    switch (event.key) {
        case SDLK_LEFT:
        case SDLK_DOWN:
            target -= move;
            break;
        case SDLK_RIGHT:
        case SDLK_UP:
            target += move;
            break;
        case SDLK_HOME:
            target = 0.0f;
            break;
        case SDLK_END:
            target = 1.0f;
            break;
        default:
            return false;
    }
    target = std::clamp(target, 0.0f, 1.0f);
    if (step > 0.0f) {
        target = std::clamp(std::round(target / step) * step, 0.0f, 1.0f);
    }
    // 键盘操作才显示焦点框。
    focus_visible_ = true;
    if (target != value) {
        value = target;
        position.retarget(target, ui.now, kMoveDuration, ui.theme.easing);
        if (on_change) {
            on_change(value);
        }
    }
    return true;
}

bool Slider::handle_event(const Event& event, const UiContext& ui) {
    if (disabled) {
        return false;
    }
    switch (event.type) {
        case Event::Type::MouseMove: {
            // 拖动中始终保持悬停态：指针拖到轨道两端外时圆点不会缩回去。
            const bool inside = pressed || hit_test(event.x, event.y);
            if (inside != hovered) {
                hovered = inside;
                refresh_dot(ui.now);
            }
            if (pressed) {
                track_pointer(event.x);
                return true;
            }
            return false;
        }
        case Event::Type::MouseDown: {
            if (event.key != 1 || !hit_test(event.x, event.y)) {
                return false;
            }
            // 鼠标点击不显示键盘焦点框；按下即跳到指针位置。
            focus_visible_ = false;
            pressed = true;
            hovered = true;
            refresh_dot(ui.now);
            track_pointer(event.x);
            return true;
        }
        case Event::Type::MouseUp: {
            if (event.key != 1 || !pressed) {
                return false;
            }
            pressed = false;
            // 松手瞬间不重判悬停：指针通常还在滑块附近，之后由 MouseMove 修正。
            refresh_dot(ui.now);
            return true;
        }
        case Event::Type::KeyDown:
            return handle_key(event, ui);
        default:
            return false;
    }
}

void Slider::draw(const Context& ctx) const {
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const double now = ctx.now;
    Painter& painter = ctx.painter;

    const float value_pos = position.value(now, kMoveDuration, theme.easing);
    const float opacity = disabled ? kDisabledOpacity : 1.0f;
    const float track_h = kTrackHeight * s;
    const float track_radius = track_h * 0.5f;
    const float thumb_radius = kThumbRadius * s;
    const float cy = track.y + track.h * 0.5f;
    const float center_x = track.x + track.w * value_pos;
    const Color value_fill =
        disabled ? theme.slider_disabled : with_alpha(theme.slider_track_value, opacity);

    // 轨道：整条中性灰，已选中段覆盖强调色。
    const Rect rail{track.x, cy - track_h * 0.5f, track.w, track_h};
    painter.fill_round_rect(
        rail, track_radius,
        disabled ? theme.slider_disabled : dim(theme.slider_track_fill, opacity));
    if (center_x - rail.x > 0.5f) {
        const Rect filled{rail.x, rail.y, center_x - rail.x, rail.h};
        painter.fill_round_rect(filled, track_radius, value_fill);
    }

    // 手柄：外圈细阴影 + 外环（深色主题深灰 / 浅色主题白色）+ 内部 token 色圆点。
    // 悬停 / 按下时外环与阴影都不动，只有中央圆点改变大小。
    const Rect thumb{center_x - thumb_radius, cy - thumb_radius, thumb_radius * 2.0f,
                     thumb_radius * 2.0f};
    painter.draw_shadow(thumb, thumb_radius,
                        with_alpha(theme.shadow_control_rest.color,
                                   theme.shadow_control_rest.color.a * opacity),
                        theme.shadow_control_rest.sigma() * s, theme.shadow_control_rest.dx * s,
                        theme.shadow_control_rest.dy * s);
    painter.fill_round_rect(thumb, thumb_radius, with_alpha(theme.slider_thumb_fill, opacity));
    const float dot_radius = dot.value(now, kDotDuration, kDotCurve) * s;
    painter.fill_circle(center_x, cy, dot_radius, value_fill);

    // 左侧说明 + 右侧数值。
    if (!label.empty()) {
        const float line_height = theme.body.line_height * s;
        draw_text(painter, ctx.text, label.c_str(), kFaceRegular, theme.body.size * s, line_height,
                  rect.x, cy - line_height * 0.5f,
                  disabled ? theme.text_disabled : theme.text_primary);
    }
    if (show_value) {
        const std::string text =
            std::to_string(static_cast<int>(std::lround(value_pos * 100.0f))) + "%";
        const float line_height = theme.caption.line_height * s;
        draw_text(painter, ctx.text, text.c_str(), kFaceRegular, theme.caption.size * s,
                  line_height, track.right() + kValueGap * s, cy - line_height * 0.5f,
                  disabled ? theme.text_disabled : theme.text_secondary);
    }

    // 键盘焦点：只有键盘操作过才画 2px 圆角框。
    if (focused_ && focus_visible_) {
        const Rect focus{track.x - kHitPadX * s, cy - 12.0f * s, track.w + kHitPadX * 2.0f * s,
                         24.0f * s};
        painter.stroke_round_rect(focus, theme.radius_small * s, theme.focus_thickness * s,
                                  theme.focus_stroke_outer);
    }
}

}  // namespace aether
