//! ColorButton：纯色块按钮。颜色与外形由调用方指定（圆形 / 圆角矩形 / 直角矩形），
//! 选中时外沿画一圈强调色，悬停时外沿给出浅色高亮。

#pragma once

#include <functional>

#include "ui/widget.h"

namespace aether {

/// 色块外形。
enum class ColorButtonShape { Circle, RoundedRect, Rect };

struct ColorButton : Widget {
    Color color{};
    ColorButtonShape shape = ColorButtonShape::Circle;
    /// 圆角半径（逻辑点，仅 RoundedRect 生效）。
    float corner_radius = 6.0f;
    /// 色块边长（逻辑点，点击区同尺寸）。
    float size = 24.0f;
    bool selected = false;
    bool disabled = false;
    /// 点击回调（在鼠标抬起且仍命中时触发）。
    std::function<void()> on_click;

    Rect rect;
    bool hovered = false;
    bool pressed = false;

    void measure(const Theme& theme, float s);
    void place(float x, float y);
    void draw(const Context& ctx) const;

    bool hit_test(float x, float y) const override;
    bool handle_event(const Event& event, const UiContext& ui) override;
};

}  // namespace aether
