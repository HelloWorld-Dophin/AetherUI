//! Label：可指定字体（内嵌 / 外部文件）、字号、粗细、斜体与颜色的文本控件。
//! PageHeader 是「标题 + 说明」组合。

#pragma once

#include <string>

#include "ui/widget.h"

namespace aether {

/// 字重：映射到字体栈里的细 / 常规 / 半粗三档。
enum class FontWeight { Light, Regular, SemiBold };

/// 水平对齐。
enum class LabelAlign { Left, Center, Right };

struct Label {
    std::string text;

    /// 内嵌字体栈下标（kFaceXxx）；< 0 时按 `weight` 选档。
    int face = -1;
    /// 外部字体文件路径：非空时优先于 `face`，首次排版时加载并缓存下标。
    std::string font_file;
    /// 编进可执行文件的字体资源名（单文件 exe）；`font_file` 为空时生效。
    std::string font_asset;
    FontWeight weight = FontWeight::Regular;
    /// 斜体（没有斜体字形，绘制时按行错位合成）。
    bool italic = false;

    /// 排版等级：只提供默认字号 / 行高，可被 `size` / `line_height` 覆盖。
    TextStyle style = TextStyle::Body;
    /// 语义色（`color` 未指定时生效）。
    TextRole role = TextRole::Primary;
    /// 显式颜色；alpha 为 0 时回退到 `role` 的颜色。
    Color color{};

    /// 覆盖排版等级的字号 / 行高（逻辑点，> 0 时生效）。
    float size = 0.0f;
    float line_height = 0.0f;
    /// 按 `layout` 给定的宽度自动换行。
    bool wrap = false;
    LabelAlign align = LabelAlign::Left;
    /// 锁定 `face`：排版时不走字体栈回退（字体页示例这类需要真实字重的文本用）。
    bool lock_face = false;

    Rect rect;

    /// 计算盒子的位置与尺寸；`width` 为 0 时按文本宽度收缩。
    void layout(TextRenderer& text_renderer, const Theme& theme, float s, float x, float y,
                float width);
    void draw(const Context& ctx) const;

private:
    /// 实际使用的字体下标（外部字体按需加载）。
    int face_index(TextRenderer& text_renderer) const;
    /// 实际使用的颜色。
    Color resolved_color(const Theme& theme) const;

    mutable std::string loaded_file_;
    mutable int loaded_face_ = -1;
};

/// 页头：标题 + 一行说明。
struct PageHeader {
    Label title;
    Label caption;

    void set(const std::string& title_text, const std::string& caption_text);
    void layout(TextRenderer& text_renderer, const Theme& theme, float s, float x, float y,
                float width);
    float bottom() const { return caption.rect.bottom(); }
    void draw(const Context& ctx) const;
};

}  // namespace aether
