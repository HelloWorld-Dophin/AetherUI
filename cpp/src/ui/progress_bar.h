//! ProgressBar：WinUI 3 风格加载条。确定型按 value 填充强调色并可选显示百分比；
//! 不确定型由绘制时刻驱动，一段滑块滑过轨道（无需外部计时器）。
//! 支持暂停 / 错误状态，只改变高亮条颜色，切换时高亮条先向左收拢再拉伸回原位。

#pragma once

#include <string>

#include "ui/widget.h"

namespace aether {

/// 加载条状态：只影响高亮条颜色，轨道始终保持中性色。
enum class ProgressState { Normal, Paused, Error };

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
    /// 高亮条状态（暂停 / 错误会换成对应警示色）。
    ProgressState state = ProgressState::Normal;

    /// 整行与轨道矩形（track 只表示背景细线的范围）。
    Rect rect;
    Rect track;

    /// 计算行高与右侧百分比区宽度。
    void measure(TextRenderer& text, const Theme& theme, float s);
    /// 摆放整行；`label_width` 是所有行共用的说明列宽（物理像素）。
    void place(float x, float y, float label_width, float s);
    void draw(const Context& ctx) const;

    /// 切换状态：与当前不同才触发「收拢 → 拉伸」动画。
    void set_state(ProgressState next, double now);

    /// 不确定型或状态动画进行中需要持续重绘。
    bool animating(double now) const;

private:
    /// 状态切换后高亮条的宽度倍率（1 → 0 → 1）。
    float switch_scale(double now) const;
    /// 数据变化后播放一次「收拢到左端 → 展开到设定值」的宽度倍率（1 → 0 → 1）。
    float reveal_scale(double now) const;

    float value_w_ = 0.0f;
    double switch_at_ = -1.0e9;
    /// 已识别的 value（-1 表示还没开始）与本次收拢 → 展开的起点时刻。
    mutable float reveal_value_ = -1.0f;
    mutable double reveal_at_ = 0.0;
};

}  // namespace aether
