//! ProgressBar：WinUI 3 风格加载条。确定型按 value 填充强调色并可选显示百分比；
//! 不确定型由绘制时刻驱动，一段滑块向右拉开再收拢（无需外部计时器）。

#pragma once

#include <string>

#include "ui/widget.h"

namespace aether {

struct ProgressBar : Widget {
    /// 左侧说明文字，空串表示没有说明列。
    std::string label;
    /// 进度 0..1，仅确定型有效。
    float value = 0.0f;
    bool indeterminate = false;
    bool disabled = false;
    /// 右侧是否显示百分比（确定型）。
    bool show_value = false;
    /// 轨道宽度（逻辑点）。
    float track_width = 320.0f;

    /// 整行与轨道矩形（高即轨道粗细）。
    Rect rect;
    Rect track;

    /// 计算行高与右侧百分比区宽度。
    void measure(TextRenderer& text, const Theme& theme, float s);
    /// 摆放整行；`label_width` 是所有行共用的说明列宽（物理像素）。
    void place(float x, float y, float label_width, float s);
    void draw(const Context& ctx) const;

    /// 不确定型需要持续重绘。
    bool animating() const { return indeterminate && !disabled; }

private:
    float value_w_ = 0.0f;
};

}  // namespace aether
