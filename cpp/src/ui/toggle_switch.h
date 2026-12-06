//! ToggleSwitch：轨道 + 史莱姆滑块，支持点击切换、按下拉伸、拖拽跟随与中点吸附。
//! 视觉与交互遵循 Fluent 开关规范。

#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace aether {

struct ToggleSwitch : Widget {
    std::string label;
    bool disabled = false;
    /// 开关状态变化回调（点击 / 拖拽 / set_on 之后）。
    std::function<void(bool)> on_change;

    /// 当前开关状态，只读；改变状态用 set_on / set_default_on。
    bool is_on() const { return on_; }

    bool hovered = false;
    bool pressed = false;
    bool dragging = false;
    float press_x = 0.0f;
    float press_fraction = 0.0f;
    bool hover_suppressed = false;

    Anim pos = Anim::at(0.0f);
    Anim grow = Anim::at(0.0f);
    Anim hover = Anim::at(0.0f);

    /// 整个控件（轨道图片 + 标签）与轨道图片区域。
    Rect rect;
    Rect track;

    void set_default_on(bool value);
    /// 以动画方式设置开关状态（等同于用户点击），滑块的位移会跟着补间。
    void set_on(bool value, double now, const Theme& theme);

    /// 计算尺寸；`label_width` 由调用方用文本度量给出。
    void measure(float label_width, const Theme& theme, float s);
    void place(float x, float y, float s);

    // ---- 交互 ----
    void update_hover(bool inside, double now, const Theme& theme);
    void update_press(float x, double now, const Theme& theme);
    void update_drag(float x, double now, const Theme& theme);
    void update_release(double now, const Theme& theme);

    bool animating(double now) const;
    void draw(const Context& ctx) const;

    bool hit_test(float x, float y) const override { return !disabled && rect.contains(x, y); }
    bool handle_event(const Event& event, const UiContext& ui) override;

private:
    /// 开关状态：颜色与滑块位置都由它派生，外部只能通过接口改。
    bool on_ = false;
};

}  // namespace aether
