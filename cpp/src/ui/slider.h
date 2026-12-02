//! Slider：WinUI 3 风格滑块——中性轨道 + 强调色已选段，圆形手柄（深灰 / 白色外环 +
//! 强调色内点 + 细阴影），支持点击跳转、拖拽跟随、步进逐格跳与键盘调节。

#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace aether {

struct Slider : Widget {
    /// 左侧说明文字，空串表示没有说明列。
    std::string label;
    /// 当前值 0..1。
    float value = 0.0f;
    /// 0 表示连续；大于 0 时拖动与方向键都按该步进逐格吸附。
    float step = 0.0f;
    bool disabled = false;
    /// 右侧是否显示百分比。
    bool show_value = false;
    /// 轨道（即手柄可移动范围）宽度，逻辑点。
    float track_width = 320.0f;
    /// 值变化回调：拖动、点击轨道、键盘调节都会触发。
    std::function<void(float)> on_change;

    bool hovered = false;
    bool pressed = false;

    /// 滑块位置的补间动画。
    Anim position = Anim::at(0.0f);
    /// 中央圆点半径的补间动画（静止 6 / 悬停 7 / 按下 5）。
    Anim dot = Anim::at(6.0f);

    /// 整行（说明 + 轨道 + 数值）与轨道矩形（高即手柄直径）。
    Rect rect;
    Rect track;

    /// 直接落位、不做动画（初始化用）。
    void set_default_value(float v);
    /// 设置值并补间过去（程序改值用）。
    void set_value(float v, double now, const Theme& theme);

    /// 计算行高与右侧数值区宽度。
    void measure(TextRenderer& text, const Theme& theme, float s);
    /// 摆放整行；`label_width` 是所有行共用的说明列宽（物理像素）。
    void place(float x, float y, float label_width, float s);

    bool animating(double now) const;
    void draw(const Context& ctx) const;

    bool hit_test(float x, float y) const override;
    bool handle_event(const Event& event, const UiContext& ui) override;

    bool focusable() const override { return !disabled; }
    bool has_focus() const override { return focused_; }
    void set_focus(bool value) override;

private:
    /// 按悬停 / 按下状态重设圆点半径的目标值。
    void refresh_dot(double now);
    /// 指针 x → 值（点击轨道与拖拽共用）。
    void track_pointer(float x);
    bool handle_key(const Event& event, const UiContext& ui);

    bool focused_ = false;
    /// 是否用键盘操作过（只有键盘焦点才画焦点框，鼠标点击不画）。
    bool focus_visible_ = false;
    /// 右侧数值区宽度（物理像素，measure 里算）。
    float value_w_ = 0.0f;
    /// 屏幕缩放（place 里记住，命中区域外扩量要跟着放大）。
    float scale_ = 1.0f;
};

}  // namespace aether
