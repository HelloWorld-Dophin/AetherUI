#include "ui/number_box.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <SDL3/SDL.h>

#include "platform/clipboard.h"
#include "ui/icons.h"

namespace aether {
namespace {

// 与 TextBox 相同的底盘尺寸（逻辑点）。
constexpr float kPaddingVertical = 12.0f;
constexpr float kPaddingHorizontal = 10.0f;
constexpr float kUnderlineThickness = 3.0f;
constexpr float kChromePadding = 4.0f;
constexpr float kClearPaddingRight = 8.0f;
constexpr float kVisibleHeight = 44.0f;
constexpr float kIconSize = 16.0f;
constexpr float kIconBox = 28.0f;

/// 规范写法：整数不带小数点；小数最多 4 位并去掉末尾多余的 0。
std::string format_number(double v, NumberMode mode) {
    char buffer[64];
    if (mode == NumberMode::Integer) {
        std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(std::llround(v)));
        return buffer;
    }
    std::snprintf(buffer, sizeof(buffer), "%.4f", v);
    std::string out = buffer;
    if (out.find('.') != std::string::npos) {
        while (!out.empty() && out.back() == '0') {
            out.pop_back();
        }
        if (!out.empty() && out.back() == '.') {
            out.pop_back();
        }
    }
    if (out == "-0") {
        out = "0";
    }
    return out;
}

}  // namespace

NumberBox::NumberBox() {
    right_icon = -1;  // 右侧按钮全部由本控件绘制
    clear_icon_ = icons::index_of("DISMISS");
    up_icon_ = icons::index_of("CHEVRON_UP");
    down_icon_ = icons::index_of("CHEVRON_DOWN");
}

Rect NumberBox::clear_rect(float s) const {
    const float box = kIconBox * s;
    // 从右往左依次是下箭头、上箭头、清除 ×，各占一个方块。
    const float right = field.right() - kClearPaddingRight * s - box * 3.0f;
    return Rect{right, field.y + kChromePadding * s + (kVisibleHeight * s - box) * 0.5f, box, box};
}

Rect NumberBox::spin_rect(float s, bool up) const {
    const float box = kIconBox * s;
    const float right = field.right() - kClearPaddingRight * s - (up ? box : 0.0f);
    return Rect{right - box, field.y + kChromePadding * s + (kVisibleHeight * s - box) * 0.5f, box,
                box};
}

bool NumberBox::valid_text(const std::string& value) const {
    if (value.empty()) {
        return true;
    }
    size_t i = 0;
    if (value[0] == '-') {
        ++i;
    }
    bool dot = false;
    for (; i < value.size(); ++i) {
        const char c = value[i];
        if (c >= '0' && c <= '9') {
            continue;
        }
        if (mode == NumberMode::Decimal && c == '.' && !dot) {
            dot = true;
            continue;
        }
        return false;
    }
    return true;
}

bool NumberBox::can_insert(const std::string& value) const {
    std::string candidate = text;
    if (has_selection()) {
        candidate.erase(static_cast<size_t>(selection_begin()),
                        static_cast<size_t>(selection_end() - selection_begin()));
    }
    candidate.insert(std::min<size_t>(static_cast<size_t>(std::max(caret, 0)), candidate.size()),
                     value);
    return valid_text(candidate);
}

double NumberBox::value() const {
    if (text.empty() || text == "-" || text == "." || text == "-.") {
        return 0.0;
    }
    return std::strtod(text.c_str(), nullptr);
}

void NumberBox::set_value(double v) {
    text = format_number(v, mode);
    caret = static_cast<int>(text.size());
    anchor = caret;
    scroll = 0.0f;
}

void NumberBox::reset() {
    if (disabled) {
        return;
    }
    set_value(std::clamp(default_value, min_value, max_value));
    if (on_change) {
        on_change(value());
    }
}

void NumberBox::normalize() {
    if (text.empty() || text == "-" || text == "." || text == "-.") {
        // 清空后自动切回基准值。
        const double fallback = std::clamp(base_value, min_value, max_value);
        set_value(fallback);
        if (on_change) {
            on_change(fallback);
        }
        return;
    }
    const std::string before = text;
    double v = value();
    if (mode == NumberMode::Integer) {
        v = std::round(v);
    }
    v = std::clamp(v, min_value, max_value);
    set_value(v);
    if (text != before && on_change) {
        on_change(v);
    }
}

void NumberBox::step_by(int direction) {
    if (disabled) {
        return;
    }
    double next = value() + static_cast<double>(direction) * step;
    if (mode == NumberMode::Integer) {
        next = std::round(next);
    }
    next = std::clamp(next, min_value, max_value);
    set_value(next);
    if (on_change) {
        on_change(next);
    }
}

void NumberBox::set_focus(bool value) {
    TextBox::set_focus(value);
    if (!value) {
        clear_hovered_ = false;
        spin_hovered_ = -1;
        normalize();
    }
}

bool NumberBox::handle_event(const Event& event, const UiContext& ui) {
    const float s = ui.s;

    switch (event.type) {
        case Event::Type::MouseMove:
            clear_hovered_ = clearable() && clear_rect(s).contains(event.x, event.y);
            spin_hovered_ = -1;
            if (!disabled) {
                if (spin_rect(s, true).contains(event.x, event.y)) {
                    spin_hovered_ = 0;
                } else if (spin_rect(s, false).contains(event.x, event.y)) {
                    spin_hovered_ = 1;
                }
            }
            return TextBox::handle_event(event, ui);
        case Event::Type::MouseDown:
            if (event.key == 1 && !disabled) {
                if (clearable() && clear_rect(s).contains(event.x, event.y)) {
                    clear();
                    return true;
                }
                if (spin_rect(s, true).contains(event.x, event.y)) {
                    step_by(1);
                    return true;
                }
                if (spin_rect(s, false).contains(event.x, event.y)) {
                    step_by(-1);
                    return true;
                }
            }
            break;
        case Event::Type::KeyDown: {
            if (focused && !disabled) {
                const bool ctrl = (event.mods & SDL_KMOD_CTRL) != 0;
                if (!ctrl && (event.key == SDLK_UP || event.key == SDLK_DOWN)) {
                    step_by(event.key == SDLK_UP ? 1 : -1);
                    return true;
                }
                if (ctrl && event.key == SDLK_V) {
                    // 粘贴前先剔除空白并校验，非法内容直接忽略。
                    std::string digits;
                    for (char c : clipboard_text()) {
                        if (c != '\n' && c != '\r' && c != '\t' && c != ' ') {
                            digits += c;
                        }
                    }
                    if (can_insert(digits)) {
                        insert_text(digits);
                    }
                    return true;
                }
            }
            break;
        }
        case Event::Type::Text:
            // 非法字符直接吞掉，光标与撤销栈都不动。
            if (focused && !disabled && !can_insert(event.text)) {
                return true;
            }
            break;
        default:
            break;
    }
    return TextBox::handle_event(event, ui);
}

void NumberBox::draw(const Context& ctx) const {
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const double now = ctx.now;
    Painter& painter = ctx.painter;
    TextRenderer& text_renderer = ctx.text;

    const float radius = theme.radius_text_box * s;
    const Rect area{field.x, field.y + kChromePadding * s, field.w, kVisibleHeight * s};

    // ---- 底盘：底边基线阴影（裁剪到底边以下）----
    const float baseline_radius = std::max(radius, 0.0f);
    const Rect baseline{area.x + baseline_radius, std::max(area.bottom() - s, area.y),
                        area.w - baseline_radius * 2.0f, s};
    const Recti saved_clip = painter.clip();
    painter.set_clip(intersect(saved_clip, cover(Rect{area.x, area.bottom() - 0.5f * s, area.w,
                                                      kChromePadding * s})));
    painter.draw_shadow(baseline, 0.0f, theme.shadow_text_box.color,
                        theme.shadow_text_box.sigma() * s, 0.0f, theme.shadow_text_box.dy * s);
    painter.set_clip(saved_clip);

    // ---- 填充 + 四周细轮廓 ----
    painter.fill_round_rect(area, radius,
                            disabled ? theme.control_fill_disabled : theme.neutral_background_1);
    painter.stroke_round_rect(area, radius, theme.stroke_thickness * s,
                              disabled ? theme.control_stroke_disabled
                                       : theme.neutral_stroke_subtle);

    // ---- 底边横向基线 ----
    painter.fill_rect(baseline, disabled ? theme.control_stroke_disabled
                                         : theme.control_stroke_secondary);

    // ---- 焦点高亮层（被圆角裁剪）----
    if (focused && !disabled) {
        const Rect band{area.x, area.bottom() - kUnderlineThickness * s, area.w,
                        kUnderlineThickness * s};
        painter.fill_round_rect_clip(area, radius, band, theme.accent_fill_default);
    }

    // ---- 文本 / 占位符 / 光标 ----
    const int face = kFaceRegular;
    const float font_size = theme.body.size * s;
    const float line_height = theme.body.line_height * s;
    const float text_x = area.x + kPaddingHorizontal * s;
    const float text_y = area.y + (area.h - line_height) * 0.5f;
    const bool show_placeholder = !focused && text.empty();
    // 清除 × 只在用户改过内容时出现，写入的默认 / 基准值不算。
    const bool show_clear = clearable();

    // 可视文本区：为清除按钮与步进按钮让位，超出部分靠水平滚动查看。
    float visible_right = area.right() - kPaddingHorizontal * s;
    if (show_clear) {
        visible_right = std::min(visible_right, clear_rect(s).x - 2.0f * s);
    }
    visible_right = std::min(visible_right, spin_rect(s, true).x - 2.0f * s);
    const float visible_w = std::max(visible_right - text_x, 8.0f * s);
    const size_t caret_index =
        std::min<size_t>(static_cast<size_t>(std::max(caret, 0)), text.size());
    const std::string caret_prefix = text.substr(0, caret_index);
    const float caret_local = text_width(text_renderer, caret_prefix.c_str(), face, font_size);

    // 让光标始终留在可视区内：超出右边界则右移内容，左移则回滚。
    if (text.empty()) {
        scroll = 0.0f;
    } else {
        const float edge = 2.0f * s;
        if (caret_local - scroll > visible_w - edge) {
            scroll = caret_local - (visible_w - edge);
        }
        if (caret_local < scroll) {
            scroll = caret_local;
        }
        const float content_w = text_width(text_renderer, text.c_str(), face, font_size);
        scroll = std::clamp(scroll, 0.0f, std::max(0.0f, content_w - visible_w + edge));
    }

    // 文本、选区与光标统一裁剪在可视区内。
    const Recti text_clip = intersect(
        saved_clip, cover(Rect{text_x, area.y + 2.0f * s, visible_w, area.h - 4.0f * s}));
    painter.set_clip(text_clip);

    // ---- 选区底色（在文字之下）----
    if (has_selection()) {
        const size_t begin = static_cast<size_t>(selection_begin());
        const size_t end = static_cast<size_t>(selection_end());
        const std::string before = text.substr(0, begin);
        const std::string chosen = text.substr(begin, end - begin);
        const float x0 =
            text_x + text_width(text_renderer, before.c_str(), face, font_size) - scroll;
        const float x1 = x0 + text_width(text_renderer, chosen.c_str(), face, font_size);
        painter.fill_rect(Rect{x0, area.y + kPaddingVertical * s, std::max(x1 - x0, s),
                               area.h - kPaddingVertical * 2.0f * s},
                          theme.text_selection);
    }

    if (show_placeholder) {
        if (!placeholder.empty()) {
            draw_text(painter, text_renderer, placeholder.c_str(), face, font_size, line_height,
                      text_x, text_y, disabled ? theme.text_disabled : theme.text_secondary);
        }
    } else {
        draw_text(painter, text_renderer, text.c_str(), face, font_size, line_height,
                  text_x - scroll, text_y,
                  disabled ? theme.text_disabled : theme.text_primary);

        if (focused) {
            // 光标闪烁按时间切换，必须持续重绘（熄灭的那半秒也要回来）。
            frame::request();
            if (!has_selection() && std::fmod(now, 1.06) < 0.53) {
                painter.fill_rect(Rect{text_x + caret_local - scroll, area.y + kPaddingVertical * s,
                                       std::max(s, 1.0f), area.h - kPaddingVertical * 2.0f},
                                  theme.text_primary);
            }
        }
    }
    painter.set_clip(saved_clip);

    // ---- 右侧按钮：清除 ×（输入中才有）+ 上下步进 ----
    if (show_clear) {
        const Rect box = clear_rect(s);
        if (clear_hovered_) {
            painter.fill_round_rect(box, theme.radius_small * s, theme.subtle_fill_secondary);
        }
        icons::draw(painter, clear_icon_, box.x + (box.w - kIconSize * s) * 0.5f,
                    box.y + (box.h - kIconSize * s) * 0.5f, kIconSize * s, theme.text_secondary,
                    s);
    }
    for (int i = 0; i < 2; ++i) {
        const bool up = i == 0;
        const Rect box = spin_rect(s, up);
        if (spin_hovered_ == i) {
            painter.fill_round_rect(box, theme.radius_small * s, theme.subtle_fill_secondary);
        }
        icons::draw(painter, up ? up_icon_ : down_icon_,
                    box.x + (box.w - kIconSize * s) * 0.5f,
                    box.y + (box.h - kIconSize * s) * 0.5f, kIconSize * s,
                    disabled ? theme.text_disabled : theme.text_secondary, s);
    }
}

}  // namespace aether
