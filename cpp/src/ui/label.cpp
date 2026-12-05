#include "ui/label.h"

#include <algorithm>

#include "platform/embedded.h"

namespace aether {
namespace {

constexpr float kTitleGap = 8.0f;

/// 字重 → 内嵌字体栈下标。
int weight_face(FontWeight weight) {
    switch (weight) {
        case FontWeight::Light:
            return kFaceLight;
        case FontWeight::Regular:
            return kFaceRegular;
        case FontWeight::SemiBold:
            return kFaceSemiBold;
    }
    return kFaceRegular;
}

int align_index(LabelAlign align) {
    switch (align) {
        case LabelAlign::Center:
            return 1;
        case LabelAlign::Right:
            return 2;
        case LabelAlign::Left:
            return 0;
    }
    return 0;
}

}  // namespace

int Label::face_index(TextRenderer& text_renderer) const {
    if (!font_file.empty()) {
        if (loaded_file_ != font_file) {
            loaded_file_ = font_file;
            loaded_face_ = text_renderer.add_face(font_file.c_str());
        }
        if (loaded_face_ >= 0) {
            return loaded_face_;
        }
    }
    if (!font_asset.empty() && loaded_file_ != font_asset) {
        loaded_file_ = font_asset;
        EmbeddedAsset asset;
        loaded_face_ = embedded_asset(font_asset.c_str(), asset)
                           ? text_renderer.add_face_memory(asset.data, asset.size)
                           : -1;
    }
    if (!font_asset.empty() && loaded_face_ >= 0) {
        return loaded_face_;
    }
    return face >= 0 ? face : weight_face(weight);
}

Color Label::resolved_color(const Theme& theme) const {
    return color.a > 0.0f ? color : role_color(theme, role);
}

void Label::layout(TextRenderer& text_renderer, const Theme& theme, float s, float x, float y,
                   float width) {
    const TypeStyle& ts = type_style(theme, style);
    const float font_size = (size > 0.0f ? size : ts.size) * s;
    const float line_height_px = (line_height > 0.0f ? line_height : ts.line_height) * s;
    const TextLayout measured =
        make_text(text_renderer, text.c_str(), face_index(text_renderer), font_size,
                  line_height_px, wrap ? width : 0.0f, align_index(align), italic, lock_face);
    rect.x = x;
    rect.y = y;
    rect.w = (wrap && width > 0.0f) ? width : measured.width;
    rect.h = std::max(measured.height, line_height_px);
}

void Label::draw(const Context& ctx) const {
    if (text.empty()) {
        return;
    }
    const TypeStyle& ts = type_style(ctx.theme, style);
    const float font_size = (size > 0.0f ? size : ts.size) * ctx.s;
    const float line_height_px = (line_height > 0.0f ? line_height : ts.line_height) * ctx.s;
    const TextLayout layout =
        make_text(ctx.text, text.c_str(), face_index(ctx.text), font_size, line_height_px,
                  wrap ? rect.w : 0.0f, align_index(align), italic, lock_face);
    float x = rect.x;
    if (align == LabelAlign::Center) {
        x = rect.x + (rect.w - layout.width) * 0.5f;
    } else if (align == LabelAlign::Right) {
        x = rect.x + rect.w - layout.width;
    }
    const float y = rect.y + (rect.h - layout.height) * 0.5f;
    ctx.text.draw(ctx.painter, layout, x, y, resolved_color(ctx.theme));
}

void PageHeader::set(const std::string& title_text, const std::string& caption_text) {
    title.text = title_text;
    title.face = kFaceSemiBold;
    title.style = TextStyle::Title;
    title.role = TextRole::Primary;
    caption.text = caption_text;
    caption.face = kFaceRegular;
    caption.style = TextStyle::Caption;
    caption.role = TextRole::Secondary;
}

void PageHeader::layout(TextRenderer& text_renderer, const Theme& theme, float s, float x, float y,
                        float width) {
    title.layout(text_renderer, theme, s, x, y, width);
    caption.layout(text_renderer, theme, s, x, title.rect.bottom() + kTitleGap * s, width);
}

void PageHeader::draw(const Context& ctx) const {
    title.draw(ctx);
    caption.draw(ctx);
}

}  // namespace aether
