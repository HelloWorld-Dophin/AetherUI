#include "ui/overlay.h"

namespace aether {

void OverlayHost::draw(const Context& ctx) const {
    for (const Overlay* overlay : items_) {
        if (overlay->overlay_visible(ctx.now)) {
            overlay->overlay_draw(ctx);
        }
    }
}

bool OverlayHost::handle_event(const Event& event, const UiContext& ui) {
    if (items_.empty()) {
        return false;
    }
    if (event.type == Event::Type::MouseMove) {
        // 悬浮高亮：所有可见浮层都要更新，不消费事件。
        for (Overlay* overlay : items_) {
            if (overlay->overlay_visible(ui.now)) {
                overlay->overlay_event(event, ui);
            }
        }
        return false;
    }
    if (event.type != Event::Type::MouseDown || event.key != 1) {
        return false;
    }

    // 后加入的在上层：从最上面往下找，命中就交给它，同时收起其余浮层。
    // 这里不能先看 overlay_visible：展开中的下拉框面板不可见，但它的闭合框要能点开。
    for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
        Overlay& target = **it;
        if (!target.overlay_hits(event.x, event.y, ui.theme, ui.s)) {
            continue;
        }
        for (Overlay* other : items_) {
            if (other != &target) {
                other->overlay_dismiss(ui.now, ui.theme);
            }
        }
        return target.overlay_event(event, ui);
    }

    // 点在空白处：全部收起，事件继续传给页面。
    dismiss_all(ui.now, ui.theme);
    return false;
}

bool OverlayHost::dismiss_all(double now, const Theme& theme) {
    bool any = false;
    for (Overlay* overlay : items_) {
        if (!overlay->overlay_visible(now)) {
            continue;
        }
        overlay->overlay_dismiss(now, theme);
        any = true;
    }
    return any;
}

OverlayHost& overlay_host() {
    static OverlayHost host;
    return host;
}

}  // namespace aether
