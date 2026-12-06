//! RadioButton：单选按钮。选中是强调色粗环（中间透出背景），未选中为中性细环；
//! 悬停 / 按下时内孔的补间与滑块手柄一致（半径 6 → 7 → 5）。组内互斥由使用方维护。

#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace aether {

struct RadioButton : Widget {
    /// 右侧说明文字。
    std::string label;
    bool disabled = false;
    /// 被选中时回调（组内互斥在回调里把其他项 set_checked(false)）。
    std::function<void()> on_select;

    /// 整行（圆 + 文字）与圆环外框。
    Rect rect;
    Rect circle;

    bool is_checked() const { return checked; }
    /// 以动画方式设置选中态。
    void set_checked(bool value, double now);
    /// 初始化用：直接吸附，不做补间。
    void set_default_checked(bool value);

    void measure(TextRenderer& text, const Theme& theme, float s);
    void place(float x, float y, float s);
    void draw(const Context& ctx) const;

    bool animating(double now) const;

    // ---- Widget：命中 / 事件 / 焦点 ----
    bool hit_test(float x, float y) const override { return !disabled && rect.contains(x, y); }
    bool focusable() const override { return !disabled; }
    bool has_focus() const override { return focused; }
    void set_focus(bool value) override;
    bool handle_event(const Event& event, const UiContext& ui) override;

private:
    /// 按选中 / 悬停 / 按下状态把内点补间到目标半径。
    void refresh_dot(double now);
    void select(double now);

    bool checked = false;
    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool focus_visible = false;

    Anim dot = Anim::at(0.0f);
    /// 选中环的出现比例（0 → 1），实现「从小放大」。
    Anim grow = Anim::at(0.0f);
    Anim hover = Anim::at(0.0f);
};

}  // namespace aether
