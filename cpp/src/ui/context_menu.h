//! ContextMenu：库级右键菜单（进程内唯一，同一时刻只可能有一个）。
//!
//! 控件只管「填内容 + 打开」：`context_menu().show(items, x, y, ui)`；
//! 绘制、命中、悬浮高亮、点空白 / Esc 收起都由本文件与浮层宿主处理，
//! 界面层不需要为每个控件持有菜单对象。

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/overlay.h"

namespace aether {

/// 一条菜单项。`separator` 为真时只画一条分隔线，其余字段忽略。
struct MenuItem {
    std::string label;
    /// 左侧图标下标（`icons::index_of("COPY")`）；-1 表示没有图标。
    int icon = -1;
    bool enabled = true;
    bool separator = false;
    std::function<void()> on_click;
};

class ContextMenu : public Overlay {
public:
    /// 打开菜单：`x,y` 是点击处（整窗坐标），`now` 用于展开动画。
    /// 条目为空时什么也不做并返回 false。
    bool show(std::vector<MenuItem> items, float x, float y, TextRenderer& text,
              const Theme& theme, float s, double now);
    void hide();
    bool is_open() const { return open_; }

    // ---- Overlay ----
    bool overlay_visible(double now) const override { return open_; }
    void overlay_draw(const Context& ctx) const override;
    bool overlay_hits(float x, float y, const Theme& theme, float s) const override;
    bool overlay_event(const Event& event, const UiContext& ui) override;
    void overlay_dismiss(double now, const Theme& theme) override;

private:
    /// 一行的位置（相对菜单左上角）。
    struct Row {
        size_t item = 0;
        float top = 0.0f;
        float height = 0.0f;
    };

    float row_height(const Theme& theme, float s) const;
    float line_height(float s) const;
    Rect row_rect(const Row& row) const;
    /// 命中的行下标（不是条目下标），未命中返回 -1。
    int hit_row(float x, float y) const;

    std::vector<MenuItem> items_;
    std::vector<Row> rows_;
    /// 展开点（点击处），越界时在绘制时向内翻转。
    float anchor_x_ = 0.0f;
    float anchor_y_ = 0.0f;
    float width_ = 0.0f;
    float height_ = 0.0f;
    /// 打开时的界面缩放，行几何都用它换算。
    float scale_ = 1.0f;
    mutable Rect bounds_{};
    int hover_ = -1;
    bool open_ = false;
    /// 展开进度 0→1：淡入 + 从上方 8 点滑入（Fluent 的 PopupThemeTransition）。
    Anim appear_ = Anim::at(0.0f);
};

/// 库级右键菜单：控件直接往里填内容，界面层不需要持有对象。
ContextMenu& context_menu();

}  // namespace aether
