//! Overlay：浮层的统一通道。
//!
//! 浮层不参与页面布局：所有页面内容（含导航、标题栏）画完之后才画浮层，
//! 因此下拉面板、提示气泡、菜单都能溢出内容区，不会被滚动视口裁掉。
//! 使用方只做两件事：内容画完后调 `draw()`，事件先交给 `handle_event()`。

#pragma once

#include <algorithm>
#include <vector>

#include "ui/widget.h"

namespace aether {

/// 一个浮层（下拉面板 / 提示气泡 / 菜单…）。坐标一律是整窗坐标。
class Overlay {
public:
    virtual ~Overlay() = default;

    /// 当前是否需要绘制（展开动画未结束也算）。
    virtual bool overlay_visible(double now) const = 0;
    /// 绘制浮层；调用方已把裁剪放开到整窗。
    virtual void overlay_draw(const Context& ctx) const = 0;
    /// 事件是否落在浮层上（含它的触发控件，如下拉框的闭合框）。
    virtual bool overlay_hits(float x, float y, const Theme& theme, float s) const = 0;
    /// 处理一条已确认落在浮层上的事件；返回 true 表示消费。
    virtual bool overlay_event(const Event& event, const UiContext& ui) = 0;
    /// 收起自己（点击别的浮层 / 点击空白 / Esc）。
    virtual void overlay_dismiss(double now, const Theme& theme) = 0;
};

/// 浮层宿主：维护 z 序（后加入的在上），负责绘制、事件分发与「点空白全部收起」。
class OverlayHost {
public:
    /// 挂入一个浮层；同一个浮层重复挂入会被忽略（`clear()` 之后可以重新挂）。
    void add(Overlay& overlay) {
        if (std::find(items_.begin(), items_.end(), &overlay) == items_.end()) {
            items_.push_back(&overlay);
        }
    }
    void clear() { items_.clear(); }

    /// 绘制全部可见浮层，后加入的盖在上面。
    void draw(const Context& ctx) const;

    /// 鼠标事件：命中某个浮层时只交给它（其余浮层顺手收起）并返回 true，
    /// 表示页面不必再处理这条事件；点在空白处则收起全部并返回 false。
    bool handle_event(const Event& event, const UiContext& ui);

    /// 收起全部浮层；返回是否有浮层被收起（Esc 可直接用它决定要不要放行）。
    bool dismiss_all(double now, const Theme& theme);

    bool empty() const { return items_.empty(); }

private:
    std::vector<Overlay*> items_;
};

/// 进程级浮层宿主：控件自己把浮层挂进来（下拉面板、右键菜单…），
/// 窗口每帧末尾调 `draw()`、每个事件先调 `handle_event()`，界面层不用自建。
OverlayHost& overlay_host();

}  // namespace aether
