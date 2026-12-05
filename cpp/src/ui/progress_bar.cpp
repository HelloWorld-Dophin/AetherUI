#include "ui/progress_bar.h"

#include <algorithm>
#include <cmath>

namespace aether {
namespace {

// 尺寸沿用 WinUI 3 ProgressBar 规格（逻辑点）。
constexpr float kRowHeight = 40.0f;
constexpr float kTrackHeight = 4.0f;
constexpr float kValueGap = 16.0f;
constexpr float kDisabledOpacity = 0.55f;
/// 不确定态单次循环时长（秒）与滑块宽度（占轨道宽度的比例）的中间值与呼吸幅度。
constexpr float kIndeterminatePeriod = 1.6f;
constexpr float kFlowWidthMid = 0.42f;
constexpr float kFlowWidthHalf = 0.14f;
constexpr float kPi = 3.14159265f;

/// 按倍率压低 alpha（token 自带不透明度，不能直接覆盖）。
Color dim(Color c, float factor) { return with_alpha(c, c.a * factor); }

}  // namespace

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
    const float opacity = disabled ? kDisabledOpacity : 1.0f;
    const float radius = track.h * 0.5f;

    if (!label.empty()) {
        const float line_h = theme.body.line_height * s;
        draw_text(painter, ctx.text, label.c_str(), kFaceRegular, theme.body.size * s, line_h,
                  rect.x, rect.y + (rect.h - line_h) * 0.5f,
                  disabled ? theme.text_disabled : theme.text_primary);
    }

    painter.fill_round_rect(track, radius, dim(theme.slider_track_fill, opacity));

    if (indeterminate) {
        if (disabled) {
            return;
        }
        // 单段滑块连贯滑过：从轨道左外侧滑入、右侧滑出，下一轮再从左侧进来。行程里始终只有
        // 这一段，不会两段同时在轨道里；速度恒定，两端也不会停住或缩成小点。
        const float phase = std::fmod(static_cast<float>(ctx.now) / kIndeterminatePeriod, 1.0f);
        const float width =
            track.w * (kFlowWidthMid - kFlowWidthHalf * std::cos(2.0f * kPi * phase));
        const float x = track.x - width + (track.w + width) * phase;
        // 只画轨道内的可见段，并按轨道两端的圆角收口：高亮不会盖住圆角，而是嵌在里面。
        const float x0 = std::max(x, track.x);
        const float x1 = std::min(x + width, track.right());
        if (x1 > x0) {
            painter.fill_round_rect(Rect{x0, track.y, x1 - x0, track.h}, radius,
                                    theme.accent_fill_default);
        }
        return;
    }

    const float clamped = std::clamp(value, 0.0f, 1.0f);
    const float filled = track.w * clamped;
    if (filled > 0.0f) {
        // 填充段至少一个轨道高，避免极小值看起来像圆点缺失。
        painter.fill_round_rect(Rect{track.x, track.y, std::max(filled, track.h), track.h}, radius,
                                dim(theme.accent_fill_default, opacity));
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
