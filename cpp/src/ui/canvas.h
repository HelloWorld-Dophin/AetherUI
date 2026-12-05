//! Canvas：自由绘画板。笔迹以「折线 + 颜色 + 线宽」记录，绘制时用 CPU 光栅重现，
//! 不额外分配像素缓冲；粗细与橡皮由外部工具条控制，画布右上角自带调色板。

#pragma once

#include <vector>

#include "ui/widget.h"

namespace aether {

struct Canvas : Widget {
    Rect rect;
    /// 圆角（逻辑点）。
    float radius = 10.0f;

    /// 当前笔刷颜色（alpha 为 0 时用主题强调色）。
    Color brush{};
    /// 当前笔刷粗细（逻辑点）。
    float brush_width = 3.0f;
    /// 橡皮：用画布底色覆盖笔迹。
    bool eraser = false;
    /// 画布右上角的调色板，空表示不显示。
    std::vector<Color> palette;
    int palette_index = 0;

    bool hit_test(float x, float y) const override { return rect.contains(x, y); }
    bool handle_event(const Event& event, const UiContext& ui) override;
    void draw(const Context& ctx) const;

    void clear() { strokes_.clear(); }
    void undo();
    bool empty() const { return strokes_.empty(); }
    int stroke_count() const { return static_cast<int>(strokes_.size()); }

private:
    struct Stroke {
        std::vector<Point> points;
        Color color;
        float width = 1.0f;
        bool eraser = false;
    };

    /// 调色板整体与第 `index` 个圆点的矩形（绘制与命中共用）。
    Rect palette_rect(float s) const;
    Rect palette_item(int index, float s) const;

    std::vector<Stroke> strokes_;
    bool drawing_ = false;
};

}  // namespace aether
