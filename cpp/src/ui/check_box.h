//! CheckBox：WinUI 3 风格复选框。20×20 方框 + 右侧文字，
//! 勾选时方框填充强调色并淡入对勾；支持未选 / 勾选 / 不确定三态。

#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace aether {

/// 复选状态；`Indeterminate` 只在 `three_state` 打开时出现。
enum class CheckState { Unchecked, Checked, Indeterminate };

struct CheckBox : Widget {
    /// 右侧说明文字。
    std::string label;
    bool disabled = false;
    /// 三态：点击循环「未选 → 勾选 → 不确定 → 未选」。
    bool three_state = false;
    /// 状态变化回调（三态时也会带上 `Indeterminate`）。
    std::function<void(CheckState)> on_change;

    /// 整行（方框 + 文字）与方框矩形。
    Rect rect;
    Rect box;

    CheckState state = CheckState::Unchecked;

    bool is_checked() const { return state == CheckState::Checked; }

    /// 以动画方式设置状态。
    void set_state(CheckState next, double now);
    /// 布尔便捷入口。
    void set_checked(bool value, double now) {
        set_state(value ? CheckState::Checked : CheckState::Unchecked, now);
    }
    /// 初始化用：直接吸附，不做补间。
    void set_default_state(CheckState next);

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
    /// 点击 / 空格：按当前状态推进一格。
    void advance(double now);

    bool hovered = false;
    bool pressed = false;
    bool focused = false;
    bool focus_visible = false;

    /// 强调色填充比例（0 → 1）。
    Anim fill = Anim::at(0.0f);
    /// 对勾 / 横杠的淡入比例。
    Anim mark = Anim::at(0.0f);
    Anim hover = Anim::at(0.0f);
    Anim press = Anim::at(0.0f);
};

}  // namespace aether
