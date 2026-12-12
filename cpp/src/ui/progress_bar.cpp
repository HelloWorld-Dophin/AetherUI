#include "ui/progress_bar.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

// 尺寸（逻辑点）：背景是一条细线，高亮条比它粗，两者垂直居中。
constexpr float kRowHeight = 40.0f;
constexpr float kTrackHeight = 2.0f;
constexpr float kBarHeight = 4.0f;
constexpr float kValueGap = 16.0f;
constexpr float kDisabledOpacity = 0.55f;
/// 不确定态单次循环时长（秒）与滑块宽度（占轨道宽度的比例）的中间值与呼吸幅度。
constexpr float kIndeterminatePeriod = 1.6f;
constexpr float kFlowWidthMid = 0.42f;
constexpr float kFlowWidthHalf = 0.14f;
constexpr float kPi = 3.14159265f;
/// 状态切换动画：先向左收拢再拉伸回原位，合计 0.6 秒。
constexpr float kSwitchDuration = 0.6f;
constexpr float kShrinkPart = 0.45f;
/// 数据变化时播放一次「收拢 → 展开到设定值」，合计 0.65 秒。
constexpr float kRevealDuration = 0.65f;

/// 按倍率压低 alpha（token 自带不透明度，不能直接覆盖）。
Color dim(Color c, float factor) { return with_alpha(c, c.a * factor); }

float smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// 暂停 / 错误状态的高亮色（浅色 / 深色主题各一套）。
Color state_color(ProgressState state, bool dark) {
    switch (state) {
        case ProgressState::Paused:
            return color_hex(dark ? 0xFCE100 : 0x9D5D00);
        case ProgressState::Error:
            return color_hex(dark ? 0xFF99A4 : 0xC42B1C);
        default:
            return color_hex(0x000000);
    }
}

}  // namespace

void ProgressBar::set_state(ProgressState next, double now) {
    if (next == state) {
        return;
    }
    state = next;
    switch_at_ = now;
}

float ProgressBar::switch_scale(double now) const {
    const float t = static_cast<float>((now - switch_at_) / kSwitchDuration);
    if (t >= 1.0f || t <= 0.0f) {
        return 1.0f;
    }
    // 前半段向左收拢到 0，后半段再从左侧拉伸回原本长度。
    return t < kShrinkPart ? 1.0f - smooth(t / kShrinkPart)
                           : smooth((t - kShrinkPart) / (1.0f - kShrinkPart));
}

bool ProgressBar::animating(double now) const {
    if (disabled) {
        return false;
    }
    // 不确定型一直在滑；确定型只有状态切换 / 数值变化后的短动画在动。
    if (indeterminate && state == ProgressState::Normal) {
        return true;
    }
    return now - switch_at_ < kSwitchDuration || now - reveal_at_ < kRevealDuration;
}

float ProgressBar::reveal_scale(double now) const {
    const float t = static_cast<float>((now - reveal_at_) / kRevealDuration);
    if (t <= 0.0f || t >= 1.0f) {
        return 1.0f;
    }
    // 前半段向右收拢到左端，后半段再向右展开到设定值。
    return t < kShrinkPart ? 1.0f - smooth(t / kShrinkPart)
                           : smooth((t - kShrinkPart) / (1.0f - kShrinkPart));
}

void ProgressBar::measure(TextRenderer& text, const Theme& theme, float s) {
    rect.h = kRowHeight * s;
    value_w_ = 0.0f;
    if (show_value && !indeterminate) {
        value_w_ =
            kValueGap * s + text_width(text, "100%", kFaceRegular, theme.caption.size * s);
    }
}

void ProgressBar::place(float x, float y, float label_width, float s) {
    rect.x = x;
    rect.y = y;
    rect.w = label_width + track_width * s + value_w_;
    const float h = kTrackHeight * s;
    track = Rect{x + label_width, y + (rect.h - h) * 0.5f, track_width * s, std::max(h, 1.0f)};
}

void ProgressBar::draw(const Context& ctx) const {
    Painter& painter = ctx.painter;
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    if (animating(ctx.now)) {
        frame::request();  // 高亮条还在动：让宿主继续出下一帧
    }
    const float opacity = disabled ? kDisabledOpacity : 1.0f;
    const float bar_h = kBarHeight * s;
    const float bar_radius = bar_h * 0.5f;
    const float cy = track.y + track.h * 0.5f;
    const float scale = switch_scale(ctx.now);
    const Color tint = state == ProgressState::Normal ? theme.accent_fill_default
                                                      : state_color(state, ctx.dark);
    const Color bar_fill = dim(tint, opacity);

    if (!label.empty()) {
        const float line_h = theme.body.line_height * s;
        draw_text(painter, ctx.text, label.c_str(), kFaceRegular, theme.body.size * s, line_h,
                  rect.x, rect.y + (rect.h - line_h) * 0.5f,
                  disabled ? theme.text_disabled : theme.text_primary);
    }

    // 背景只用一条细线，高亮条画在它上面。
    painter.fill_round_rect(track, track.h * 0.5f, dim(theme.slider_track_fill, opacity));

    if (indeterminate && state == ProgressState::Normal) {
        if (disabled) {
            return;
        }
        // 单段滑块连贯滑过：从轨道左外侧滑入、右侧滑出，下一轮再从左侧进来。行程里始终只有
        // 这一段，不会两段同时在轨道里；速度恒定，两端也不会停住或缩成小点。
        const float phase =
            static_cast<float>(std::fmod(static_cast<float>(ctx.now) / kIndeterminatePeriod, 1.0f));
        const float width =
            track.w * (kFlowWidthMid - kFlowWidthHalf * std::cos(2.0f * kPi * phase));
        const float x = track.x - width + (track.w + width) * phase;
        // 只画轨道内的可见段，并按轨道两端的范围收口。
        const float x0 = std::max(x, track.x);
        const float x1 = std::min(x + width, track.right());
        const float visible = (x1 - x0) * scale;
        if (visible > 0.0f) {
            painter.fill_round_rect(Rect{x0, cy - bar_h * 0.5f, visible, bar_h}, bar_radius,
                                    bar_fill);
        }
        return;
    }

    const float clamped = std::clamp(value, 0.0f, 1.0f);
    // 运行中：数据一变就重放一次「收拢 → 展开」；暂停 / 错误只由状态切换动画驱动。
    float reveal = 1.0f;
    if (state == ProgressState::Normal) {
        if (reveal_value_ < 0.0f || reveal_value_ != clamped) {
            reveal_value_ = clamped;
            reveal_at_ = ctx.now;
        }
        reveal = reveal_scale(ctx.now);
    }
    // 填充段至少一个高亮条高度，避免极小值看起来像圆点缺失。
    const float base = std::max(track.w * clamped, bar_h);
    const float filled = std::min(base * scale * reveal, track.w);
    if (filled > 0.0f) {
        painter.fill_round_rect(Rect{track.x, cy - bar_h * 0.5f, filled, bar_h}, bar_radius,
                                bar_fill);
    }

    if (show_value) {
        const std::string text = std::to_string(static_cast<int>(clamped * 100.0f + 0.5f)) + "%";
        const float line_h = theme.caption.line_height * s;
        draw_text(painter, ctx.text, text.c_str(), kFaceRegular, theme.caption.size * s, line_h,
                  track.right() + kValueGap * s, rect.y + (rect.h - line_h) * 0.5f,
                  disabled ? theme.text_disabled : theme.text_secondary);
    }
}

}  // namespace aether
