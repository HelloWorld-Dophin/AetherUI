//! NumberBox：独立的数字输入框控件。编辑行为（选区 / 撤销 / 输入法 / 滚动）沿用
//! TextBox 的实现，底盘与右侧按钮由本控件自行绘制：清除 ×、上下步进箭头。

#pragma once

#include <functional>
#include <string>

#include "ui/text_box.h"

namespace aether {

/// 数字输入模式：整数只接受数字与前导负号；小数额外允许一个小数点。
enum class NumberMode { Integer, Decimal };

struct NumberBox : TextBox {
    NumberMode mode = NumberMode::Integer;
    /// 可输入范围（含端点），失去焦点或步进后按此钳制。
    double min_value = -1.0e9;
    double max_value = 1.0e9;
    /// 步进量：点击上下箭头或按 ↑ / ↓ 时使用。
    double step = 1.0;
    /// 默认值：`reset()` 时恢复到的数值。
    double default_value = 0.0;
    /// 基准值：文本被清空后（失焦整理时）自动切回的数据。
    double base_value = 0.0;
    /// 数值变化回调（步进、钳制整理之后）。
    std::function<void(double)> on_change;

    NumberBox();

    /// 恢复默认值。
    void reset();

    /// 当前值（文本为空或非法时按 0 处理）。
    double value() const;
    /// 写入数值：按范围钳制并格式化成文本。
    void set_value(double v);
    /// 把文本整理成范围内的规范写法（失焦时自动调用）。
    void normalize();
    /// 按步长前进 `direction` 步（+1 加、-1 减）并钳制。
    void step_by(int direction);

    /// 清除按钮方块：仅聚焦且有内容时显示。
    Rect clear_rect(float s) const;
    /// 步进方块：`up` 为上箭头，否则为下箭头。
    Rect spin_rect(float s, bool up) const;

    void draw(const Context& ctx) const;

    // ---- Widget：事件与焦点 ----
    bool handle_event(const Event& event, const UiContext& ui) override;
    void set_focus(bool value) override;

private:
    /// 文本是否是当前模式下合法的数字写法。
    bool valid_text(const std::string& value) const;
    /// 在当前光标位置插入 `value` 后是否仍然合法。
    bool can_insert(const std::string& value) const;
    /// 是否显示清除 ×：蓝色高亮条亮起（获得焦点）且有内容时显示。
    bool clearable() const { return !disabled && focused && !text.empty(); }

    int clear_icon_ = -1;
    int up_icon_ = -1;
    int down_icon_ = -1;
    mutable bool clear_hovered_ = false;
    mutable int spin_hovered_ = -1;
};

}  // namespace aether
