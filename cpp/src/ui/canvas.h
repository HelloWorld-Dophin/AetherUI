//! Canvas：画布控件。只负责「一张画布 + 绘制 / 颜色 / 粗细 / 橡皮」，
//! 调色板、工具按钮等一律由调用方用其它控件拼装。
//!
//! 笔迹画到 2 倍分辨率的离屏层（等距圆盘落笔，天然连续），橡皮把像素清零实现
//! **真正的擦除**；上屏前 2×2 降采样，边缘因此拿到 4 级灰度抗锯齿。
//! 笔迹按相对坐标记录，窗口缩放后重放不失真。

#pragma once

#include <cstdint>
#include <vector>

#include "ui/widget.h"

namespace aether {

struct Canvas : Widget {
    Rect rect;
    /// 圆角（逻辑点）。
    float radius = 10.0f;

    // ---- 绘制接口 ----
    /// 笔刷颜色（alpha 为 0 时用主题强调色）。
    void set_brush_color(Color color) { brush_ = color; }
    Color brush_color() const { return brush_; }
    /// 笔刷粗细（逻辑点）。
    void set_brush_width(float width) { brush_width_ = width; }
    float brush_width() const { return brush_width_; }
    /// 橡皮：擦除笔迹到透明，而不是用颜色覆盖。
    void set_eraser(bool on) { eraser_ = on; }
    bool eraser() const { return eraser_; }

    void clear();
    void undo();
    bool empty() const { return strokes_.empty(); }
    int stroke_count() const { return static_cast<int>(strokes_.size()); }

    bool hit_test(float x, float y) const override { return rect.contains(x, y); }
    bool handle_event(const Event& event, const UiContext& ui) override;
    void draw(const Context& ctx) const;

private:
    struct Stroke {
        /// 相对画布左上角的归一化坐标（0..1），窗口缩放后按比例重放。
        std::vector<Point> points;
        Color color;
        float width = 1.0f;
        bool eraser = false;
    };

    /// 按当前尺寸与缩放重建离屏层（重放全部笔迹）。
    void rebuild(float s) const;
    /// 把一条笔迹画进离屏层（像素坐标，已含超采样倍率）。
    void replay(const Stroke& stroke, float s) const;
    /// 只画新增的一段（拖动过程中增量上屏）。
    void replay_segment(const Stroke& stroke, size_t from, float s) const;
    /// 2×2 降采样到 1× 显示缓冲。
    void refresh_display() const;

    std::vector<Stroke> strokes_;
    bool drawing_ = false;
    Color brush_{};
    float brush_width_ = 3.0f;
    bool eraser_ = false;

    /// 2 倍超采样层（预乘 ARGB）。
    mutable std::vector<uint32_t> layer_;
    mutable int layer_w_ = 0;
    mutable int layer_h_ = 0;
    mutable float layer_scale_ = 0.0f;
    /// 层内容有更新，下一帧需要重新降采样。
    mutable bool layer_dirty_ = true;
    /// 降采样后的显示缓冲（1×）。
    mutable std::vector<uint32_t> display_;
};

}  // namespace aether
