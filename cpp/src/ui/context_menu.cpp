#include "ui/context_menu.h"

#include <algorithm>
#include <utility>

#include "ui/icons.h"

namespace aether {
namespace {

constexpr float kPanelPadding = 4.0f;
constexpr float kRowHeight = 32.0f;
constexpr float kSeparatorHeight = 9.0f;
/// 图标列：左内边距 + 图标边长 + 图标与文字的间距。
constexpr float kIconLeft = 10.0f;
constexpr float kIconSize = 16.0f;
constexpr float kIconGap = 6.0f;
constexpr float kTextRight = 12.0f;
constexpr float kMinWidth = 140.0f;
/// 展开动画：Fluent 的 ControlFastAnimationDuration（167ms）+ Direct Entrance 曲线。
constexpr float kOpenDuration = 0.167f;
/// 起始位置在目标位置上方 8 逻辑点，滑入到位。
constexpr float kSlideDistance = 8.0f;

float text_inset(float s) { return kIconLeft + kIconSize + kIconGap; }

}  // namespace

float ContextMenu::row_height(const Theme& theme, float s) const {
    return std::max(kRowHeight * s, theme.body.line_height * s + 12.0f * s);
}

float ContextMenu::line_height(float s) const { return kSeparatorHeight * s; }

bool ContextMenu::show(std::vector<MenuItem> items, float x, float y, TextRenderer& text,
                       const Theme& theme, float s, double now) {
    hide();
    if (items.empty()) {
        return false;
    }
    items_ = std::move(items);
    anchor_x_ = x;
    anchor_y_ = y;
    scale_ = s;

    float widest = 0.0f;
    float top = kPanelPadding * s;
    for (size_t i = 0; i < items_.size(); ++i) {
        const MenuItem& item = items_[i];
        const float height = item.separator ? line_height(s) : row_height(theme, s);
        rows_.push_back(Row{i, top, height});
        top += height;
        if (item.separator) {
            continue;
        }
        widest = std::max(widest, text_width(text, item.label.c_str(), kFaceRegular,
                                             theme.body.size * s));
    }
    width_ = std::max(kMinWidth * s,
                      widest + (kPanelPadding * 2.0f + text_inset(s) + kTextRight) * s);
    height_ = top + kPanelPadding * s;
    bounds_ = Rect{anchor_x_, anchor_y_, width_, height_};
    open_ = true;
    // 展开动画：从 0 起跑（`Anim::value` 在动画没结束时会让宿主继续出帧）。
    appear_.snap(0.0f);
    appear_.retarget(1.0f, now, kOpenDuration, Theme::focus_underline());
    // 挂到浮层宿主上：幂等，宿主被清空后能自动重新挂回。
    overlay_host().add(*this);
    return true;
}

void ContextMenu::hide() {
    open_ = false;
    hover_ = -1;
    appear_.snap(0.0f);
    items_.clear();
    rows_.clear();
}

Rect ContextMenu::row_rect(const Row& row) const {
    return Rect{bounds_.x + kPanelPadding * scale_, bounds_.y + row.top,
                bounds_.w - kPanelPadding * 2.0f * scale_, row.height};
}

int ContextMenu::hit_row(float x, float y) const {
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (row_rect(rows_[i]).contains(x, y)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ContextMenu::overlay_hits(float x, float y, const Theme& theme, float s) const {
    (void)theme;
    (void)s;
    return open_ && bounds_.contains(x, y);
}

bool ContextMenu::overlay_event(const Event& event, const UiContext& ui) {
    if (!open_) {
        return false;
    }
    if (event.type == Event::Type::MouseMove) {
        const int row = hit_row(event.x, event.y);
        if (row < 0) {
            hover_ = -1;
            return false;
        }
        const size_t index = rows_[static_cast<size_t>(row)].item;
        const MenuItem& item = items_[index];
        hover_ = (!item.separator && item.enabled) ? static_cast<int>(index) : -1;
        return false;
    }
    if (event.type != Event::Type::MouseDown || event.key != 1) {
        return false;
    }
    const int row = hit_row(event.x, event.y);
    if (row < 0) {
        return true;  // 点在面板空白处：吃掉，不关闭
    }
    const MenuItem& item = items_[rows_[static_cast<size_t>(row)].item];
    if (item.separator || !item.enabled) {
        return true;
    }
    // 先拷出回调再关菜单：回调里可能重新打开别的菜单。
    std::function<void()> action = item.on_click;
    hide();
    if (action) {
        action();
    }
    return true;
}

void ContextMenu::overlay_dismiss(double now, const Theme& theme) {
    (void)now;
    (void)theme;
    hide();
}

void ContextMenu::overlay_draw(const Context& ctx) const {
    if (!open_ || items_.empty()) {
        return;
    }
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    Painter& painter = ctx.painter;

    // 贴住点击点展开；越出窗口就向内翻转，保证整块可见。
    const Recti window = painter.clip();
    float x = anchor_x_;
    float y = anchor_y_;
    if (x + width_ > static_cast<float>(window.right())) {
        x = std::max(static_cast<float>(window.x), x - width_);
    }
    if (y + height_ > static_cast<float>(window.bottom())) {
        y = std::max(static_cast<float>(window.y), y - height_);
    }
    bounds_ = Rect{x, y, width_, height_};

    // 展开动画：淡入 + 从上方滑入（命中区域仍用最终位置，位移只影响观感）。
    const float t = std::clamp(appear_.value(ctx.now, kOpenDuration, Theme::focus_underline()),
                               0.0f, 1.0f);
    const Rect panel = bounds_.offset(0.0f, -(1.0f - t) * kSlideDistance * s);
    const auto fade = [t](Color color) { return with_alpha(color, color.a * t); };

    const float radius = theme.radius_overlay * s;
    painter.fill_round_rect(panel, radius, fade(theme.neutral_background_1));
    painter.stroke_round_rect(panel, radius, theme.stroke_thickness * s,
                              fade(ctx.dark ? color_rgba8(0x00, 0x00, 0x00, 0.50f)
                                            : color_rgba8(0x00, 0x00, 0x00, 0.10f)));

    const float font = theme.body.size * s;
    const float line = theme.body.line_height * s;
    for (const Row& row : rows_) {
        const MenuItem& item = items_[row.item];
        const Rect box = row_rect(row).offset(0.0f, panel.y - bounds_.y);
        if (item.separator) {
            painter.fill_rect(Rect{panel.x + 8.0f * s, box.y, panel.w - 16.0f * s, s},
                              fade(theme.control_stroke_secondary));
            continue;
        }
        if (item.enabled && hover_ == static_cast<int>(row.item)) {
            painter.fill_round_rect(box, theme.radius_control * s, fade(theme.subtle_fill_secondary));
        }
        const Color ink = fade(item.enabled ? theme.text_primary : theme.text_disabled);
        if (item.icon >= 0) {
            icons::draw(painter, item.icon, box.x + kIconLeft * s,
                        box.y + (box.h - kIconSize * s) * 0.5f, kIconSize * s, ink, s);
        }
        draw_text(painter, ctx.text, item.label.c_str(), kFaceRegular, font, line,
                  box.x + text_inset(s) * s, box.y + (box.h - line) * 0.5f, ink);
    }
}

ContextMenu& context_menu() {
    static ContextMenu menu;
    return menu;
}

}  // namespace aether
