//! ScrollBar：只负责「数值 + 外观 + 交互」的滚动条。
//! 12px 占位厚度、6px 可视厚度、悬浮渐显轨道。

#pragma once

#include "ui/widget.h"

namespace aether {

struct ScrollBar {
    double min = 0.0;
    double max = 1.0;
    double value = 0.0;
    double page_size = 0.0;

    bool disabled = false;
    /// 只在滚动 / 悬停 / 拖动时才显示，停下片刻后淡出（默认常显）。
    bool auto_hide = false;
    bool hovered = false;
    bool dragging = false;
    float grab = 0.0f;
    float extent = 0.0f;

    Anim hover = Anim::at(0.0f);
    Anim press = Anim::at(0.0f);
    /// 自动隐藏时的可见度。
    mutable Anim fade = Anim::at(1.0f);

    Rect rect;
    float scale = 1.0f;

    /// 是否只在滚动时显示滚动条。
    void set_auto_hide(bool value) { auto_hide = value; }

    void layout(float x, float y, float w, float h, float s);
    void set_range(double lo, double hi);
    void set_page_size(double size);
    void set_value(double v);

    void press_at(float position, double now, const Theme& theme);
    void drag_to(float position);
    void release(double now, const Theme& theme);
    void wheel(float delta, double now);
    /// 悬停 / 按下 / 拖动 / 抬起（`event.y` 为窗口像素坐标）。
    bool handle_event(const Event& event, const UiContext& ui);
    bool animating(double now) const;

    void draw(const Context& ctx) const;

private:
    float track_length() const;
    float thumb_length() const;
    float thumb_start() const;
    void apply(double v);
    /// 记录一次滚动 / 悬停 / 拖动，自动隐藏据此计时。
    void touch(double now) { active_at_ = now; }

    /// 最近一次滚动 / 悬停 / 拖动的时刻。
    mutable double active_at_ = -1.0e9;
};

}  // namespace aether
