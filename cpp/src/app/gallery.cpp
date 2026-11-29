#include "app/gallery.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include <SDL3/SDL.h>

#include "platform/clipboard.h"
#include "ui/icons.h"
#include "platform/distro.h"
#include "platform/paths.h"
#include "ui/layout.h"

namespace aether {
namespace {

// 输入框页在 `boxes_` 中的下标。
constexpr int kBoxText = 0;
constexpr int kBoxNumeric = 1;
constexpr int kBoxDisabled = 2;
constexpr int kBoxIcon = 3;

constexpr int kIconColumns = 3;
constexpr float kIconsViewportHeight = 512.0f;
constexpr float kIconsRowGap = 12.0f;
constexpr float kIconCellHeight = 88.0f;
constexpr float kTileGap = 8.0f;
constexpr float kFontCardHeight = 70.0f;
constexpr float kFontCardGap = 8.0f;
constexpr float kRowGap = 12.0f;
/// 关于页「信息行」左侧说明列的宽度（逻辑点）。
constexpr float kInfoLabelWidth = 88.0f;

// 关于页的更新日志（最新的在前）。
const ChangelogEntry kChangelog[] = {
    {"0.2.0", "2026-11-29", "新增滑块控件演示、图标改用 lunasvg 渲染、更新日志。"},
    {"0.1.0", "2026-11-28", "关于页显示系统版本，封装 Label 控件，Windows 单文件 exe 打包。"},
    {"0.0.1", "2026-11-26", "首个 deb 包与 GitHub Actions 打包流程。"},
};

constexpr int kChangelogCount = static_cast<int>(sizeof(kChangelog) / sizeof(kChangelog[0]));

// 滑块（WinUI 3 Slider 尺寸）。
constexpr float kSliderLabelWidth = 120.0f;
constexpr float kSliderTrackWidth = 320.0f;
constexpr float kSliderRowHeight = 40.0f;
constexpr float kSliderTrackHeight = 4.0f;
constexpr float kSliderThumbRadius = 10.0f;
/// 手柄内部的强调色圆点半径（直径 12）。
constexpr float kSliderThumbDotRadius = 6.0f;
constexpr float kSliderValueGap = 16.0f;
constexpr float kSliderHoverDuration = 0.167f;
/// 键盘没有指定步进时的默认增量。
constexpr float kSliderKeyStep = 0.05f;
/// 圆点尺寸动画：一次补间完成放大 / 缩小，带轻微过冲，比两段叠加更顺。
constexpr float kSliderDotDuration = 0.2f;
constexpr CubicBezier kSliderDotCurve{0.32f, 1.28f, 0.36f, 1.0f};

struct FontCard {
    const char* name;
    const char* family;
    int face;
    const char* sample;
};

const FontCard kFontCards[] = {
    {"更纱黑体 Light", "Sarasa UI SC", kFaceLight, "AetherUI 字体展示 · 0123 · The quick brown fox"},
    {"更纱黑体 Regular", "Sarasa UI SC", kFaceRegular, "AetherUI 字体展示 · 0123 · The quick brown fox"},
    {"更纱黑体 SemiBold", "Sarasa UI SC", kFaceSemiBold,
     "AetherUI 字体展示 · 0123 · The quick brown fox"},
    {"JetBrains Mono Regular", "JetBrains Mono", kFaceMono, "fn main() { println!(\"AetherUI\"); }"},
    {"JetBrains Mono SemiBold", "JetBrains Mono", kFaceMonoSemiBold,
     "fn main() { println!(\"AetherUI\"); }"},
    {"Noto Sans Symbols 2", "Noto Sans Symbols 2", kFaceSymbols, "→ ✓ ★ ♥ ⚙ ⌘ ⚡ ✉"},
    {"Noto Emoji", "Noto Emoji", kFaceEmoji, "😀 🚀 ❤️ 🌏 🔧 ✨"},
};

constexpr int kFontCardCount = static_cast<int>(sizeof(kFontCards) / sizeof(kFontCards[0]));

/// 不区分大小写的子串匹配（`needle` 需已转小写）。
bool name_contains(const char* name, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    const size_t length = needle.size();
    for (const char* p = name; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < length && p[i] != '\0' &&
               std::tolower(static_cast<unsigned char>(p[i])) == needle[i]) {
            ++i;
        }
        if (i == length) {
            return true;
        }
    }
    return false;
}

std::string to_lower_ascii(const std::string& value) {
    std::string result = value;
    for (char& c : result) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

}  // namespace

Gallery::Gallery(TextRenderer& text, const std::string& title, const AppIcon& icon)
    : text_(text) {
    themes_.set_system_dark(true);
    build_widgets();
    title_bar_.title = title;
    title_bar_.icon = icon;
}

void Gallery::build_widgets() {
    icon_home_ = icons::index_of("HOME");
    icon_cursor_ = icons::index_of("CURSOR");
    icon_control_button_ = icons::index_of("CONTROL_BUTTON");
    icon_chevron_down_ = icons::index_of("CHEVRON_DOWN");
    icon_toggle_ = icons::index_of("TOGGLE");
    icon_slider_ = icons::index_of("FILTER");
    icon_text_font_ = icons::index_of("TEXT_FONT");
    icon_grid_ = icons::index_of("GRID");
    icon_info_ = icons::index_of("INFO");
    icon_copy_ = icons::index_of("COPY");
    icon_dismiss_ = icons::index_of("DISMISS");

    const Theme& theme = themes_.theme();

    // ---- 导航：8 个主条目 + 「关于」固定底部 ----
    const struct {
        const char* label;
        int icon;
    } nav_specs[9] = {
        {"主页", icon_home_},           {"输入框", icon_cursor_},
        {"按钮", icon_control_button_}, {"下拉框", icon_chevron_down_},
        {"开关", icon_toggle_},         {"滑块", icon_slider_},
        {"字体", icon_text_font_},      {"图标", icon_grid_},
        {"关于", icon_info_},
    };
    for (int i = 0; i < 8; ++i) {
        NavItem item;
        item.label = nav_specs[i].label;
        item.icon = nav_specs[i].icon;
        nav_.items.push_back(item);
    }
    NavItem about;
    about.label = nav_specs[8].label;
    about.icon = nav_specs[8].icon;
    nav_.footer.push_back(about);
    nav_.items[0].selected = true;
    nav_.scrollbar = true;
    nav_.corner_radius = 0.0f;
    nav_.on_select = [this](int index) { set_page(static_cast<Page>(index), now_); };

    // ---- 输入框 ----
    boxes_.resize(4);
    boxes_[kBoxText].placeholder = "请输入文本";
    boxes_[kBoxNumeric].placeholder = "仅数字，可带一个前导负号";
    boxes_[kBoxNumeric].numeric_only = true;
    boxes_[kBoxDisabled].placeholder = "禁用状态";
    boxes_[kBoxDisabled].disabled = true;
    boxes_[kBoxIcon].placeholder = "右侧为自定义图标，点击触发回调";
    boxes_[kBoxIcon].right_icon = icon_info_;
    boxes_[kBoxIcon].right_icon_custom = true;
    for (TextBox& box : boxes_) {
        box.right_icon = box.right_icon_custom ? icon_info_ : icon_dismiss_;
    }
    for (TextBox& box : boxes_) {
        focus_.add(&box);
    }

    // ---- 下拉框：四种组合 ----
    const struct {
        int icon;
        const char* label;
        bool disabled;
        bool selected;
        PanelPlacement placement;
    } dropdown_specs[4] = {
        {icon_home_, "启用 · 带图标", false, true, PanelPlacement::Center},
        {icon_control_button_, "禁用 · 带图标", true, false, PanelPlacement::Below},
        {icon_info_, "启用 · 无图标", false, true, PanelPlacement::Center},
        {-1, "禁用 · 无图标", true, false, PanelPlacement::Above},
    };
    dropdowns_.clear();
    for (const auto& spec : dropdown_specs) {
        Dropdown dropdown;
        DropdownOption option;
        option.icon = spec.icon;
        option.label = spec.label;
        option.disabled = spec.disabled;
        dropdown.items.push_back(option);
        if (spec.selected) {
            dropdown.selected = 0;
        }
        dropdown.placement = spec.placement;
        dropdown.width = 280.0f;
        dropdowns_.push_back(dropdown);
    }

    // ---- 面板位置演示：上方 / 居中 / 下方 ----
    placement_dropdowns_.clear();
    const struct {
        PanelPlacement placement;
        const char* name;
    } placement_specs[3] = {
        {PanelPlacement::Above, "上方"},
        {PanelPlacement::Center, "居中"},
        {PanelPlacement::Below, "下方"},
    };
    for (const auto& spec : placement_specs) {
        Dropdown dropdown;
        for (int n = 1; n <= 3; ++n) {
            DropdownOption option;
            option.label = std::string(spec.name) + " · 选项 " + std::to_string(n);
            dropdown.items.push_back(option);
        }
        dropdown.selected = 0;
        dropdown.placement = spec.placement;
        dropdown.width = 280.0f;
        placement_dropdowns_.push_back(dropdown);
    }

    for (Dropdown& dropdown : dropdowns_) {
        dropdown.on_select = [this](int index) {
            const DropdownOption* item = dropdowns_[static_cast<size_t>(index)].selected_item();
            if (item != nullptr) {
                dropdown_notice_ = item->label;
            }
        };
    }

    // ---- 按钮：Primary / Standard 各四个 ----
    const struct {
        bool primary;
        int icon;
        const char* label;
        bool disabled;
    } button_specs[8] = {
        {true, icon_control_button_, "", false},
        {true, -1, "主要文字", false},
        {true, icon_control_button_, "主要按钮", false},
        {true, icon_control_button_, "禁用主要", true},
        {false, icon_control_button_, "", false},
        {false, -1, "标准文字", false},
        {false, icon_control_button_, "标准按钮", false},
        {false, icon_control_button_, "禁用标准", true},
    };
    buttons_.clear();
    for (const auto& spec : button_specs) {
        Button button;
        button.label = spec.label;
        button.icon = spec.icon;
        button.primary = spec.primary;
        button.disabled = spec.disabled;
        button.measure(text_, theme, 1.0f);
        button.on_click = [this]() { ++button_clicks_; };
        buttons_.push_back(button);
    }

    // ---- 图标页：图标卡片（右下角为复制按钮）----
    icon_tiles_.clear();
    icon_tiles_.resize(static_cast<size_t>(icons::kIconSourceCount));
    for (size_t i = 0; i < icon_tiles_.size(); ++i) {
        IconTile& tile = icon_tiles_[i];
        tile.icon = static_cast<int>(i);
        tile.name = icons::name_of(static_cast<int>(i));
        tile.visible = false;
        tile.action.icon = icon_copy_;
        tile.action.compact = true;
        tile.action.measure(text_, theme, 1.0f);
        tile.action.on_click = [this, i]() {
            copied_icon_ = static_cast<int>(i);
            set_clipboard_text(icons::name_of(static_cast<int>(i)));
        };
    }

    // ---- 图标页：搜索框（右侧换成内嵌放大镜）----
    icon_search_.placeholder = "搜索图标名称";
    icon_search_.right_icon = icons::index_of("SEARCH");
    icon_search_.right_icon_custom = true;
    icon_search_.width = 320.0f;
    focus_.add(&icon_search_);

    // ---- 开关 ----
    toggles_[0].label = "启用状态";
    toggles_[0].set_default_on(true);
    toggles_[1].label = "禁用状态";
    toggles_[1].set_default_on(true);
    toggles_[1].disabled = true;

    // ---- 滑块：四种状态，视觉与交互先在 demo 里 ----
    sliders_.assign(4, SliderDemo{});
    sliders_[0].label = "默认";
    sliders_[0].value = 0.4f;
    sliders_[1].label = "显示当前值";
    sliders_[1].value = 0.65f;
    sliders_[1].show_value = true;
    sliders_[2].label = "步进 10%";
    sliders_[2].value = 0.3f;
    sliders_[2].step = 0.1f;
    sliders_[2].show_value = true;
    sliders_[3].label = "禁用";
    sliders_[3].value = 0.5f;
    sliders_[3].show_value = true;
    sliders_[3].disabled = true;
    for (SliderDemo& slider : sliders_) {
        slider.position.snap(slider.value);
        slider.dot.snap(kSliderThumbDotRadius);
    }

    // ---- 标题栏 ----
    title_bar_.corner_radius = 0.0f;

    // ---- 右上角主题下拉框 ----
    const char* preferences[] = {"跟随系统", "浅色", "深色"};
    theme_dropdown_.items.clear();
    for (const char* label : preferences) {
        DropdownOption option;
        option.label = label;
        theme_dropdown_.items.push_back(option);
    }
    theme_dropdown_.selected = ThemeManager::kFollowSystem;
    theme_dropdown_.placement = PanelPlacement::Below;
    theme_dropdown_.width = 0.0f;
    theme_dropdown_.on_select = [this](int index) {
        themes_.set_system_dark(host_.system_dark());
        themes_.set_preference(index);
        theme_dropdown_.selected = themes_.preference();
    };

    // ---- 字体页卡片 ----
    font_cards_.assign(static_cast<size_t>(kFontCardCount), Card{});
    font_meta_.resize(static_cast<size_t>(kFontCardCount));
    font_sample_.resize(static_cast<size_t>(kFontCardCount));
    for (int i = 0; i < kFontCardCount; ++i) {
        font_meta_[static_cast<size_t>(i)].text =
            std::string(kFontCards[i].name) + " · " + kFontCards[i].family;
        font_meta_[static_cast<size_t>(i)].style = TextStyle::Caption;
        font_meta_[static_cast<size_t>(i)].role = TextRole::Secondary;

        Label& sample = font_sample_[static_cast<size_t>(i)];
        sample.text = kFontCards[i].sample;
        sample.face = kFontCards[i].face;
        sample.style = TextStyle::Body;
        sample.role = TextRole::Primary;
        sample.size = 20.0f;
        sample.line_height = 26.0f;
    }

    // ---- 字体页：标签控件演示（字号 / 字重 / 斜体 / 颜色 / 外部字体文件）----
    external_font_ = find_asset("fonts/JetBrainsMono-SemiBold.ttf");
    // 单文件 exe 里没有 assets 目录，改用编进资源的同名条目。
    if (external_font_.empty()) {
        external_font_asset_ = "JetBrainsMono-SemiBold.ttf";
    }
    label_demo_caption_.text = "Label 控件：可指定字体（内嵌或外部文件）、字号、字重、斜体与颜色";
    label_demo_caption_.style = TextStyle::Caption;
    label_demo_caption_.role = TextRole::Secondary;

    label_demo_.clear();
    const struct {
        const char* text;
        float size;
        FontWeight weight;
        bool italic;
        TextRole role;
        bool external;
    } demo_specs[] = {
        {"Label · 14 · Regular · Primary", 14.0f, FontWeight::Regular, false, TextRole::Primary,
         false},
        {"Label · 20 · SemiBold · Accent", 20.0f, FontWeight::SemiBold, false, TextRole::Accent,
         false},
        {"Label · 16 · Light · Secondary", 16.0f, FontWeight::Light, false, TextRole::Secondary,
         false},
        {"Label · 18 · Italic（合成斜体）", 18.0f, FontWeight::Regular, true, TextRole::Primary,
         false},
        {"Label · 15 · 外部字体 JetBrains Mono", 15.0f, FontWeight::Regular, false,
         TextRole::Primary, true},
    };
    for (const auto& spec : demo_specs) {
        Label label;
        label.text = spec.text;
        label.size = spec.size;
        label.weight = spec.weight;
        label.italic = spec.italic;
        label.role = spec.role;
        label.style = TextStyle::Body;
        if (spec.external) {
            if (!external_font_.empty()) {
                label.font_file = external_font_;
            } else if (!external_font_asset_.empty()) {
                label.font_asset = external_font_asset_;
            }
        }
        label_demo_.push_back(label);
    }

    // 主页 / 关于页正文
    paragraph_.style = TextStyle::BodyLarge;
    paragraph_.role = TextRole::Secondary;
    paragraph_.wrap = true;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;

    // 关于页：系统版本行（说明用三级色，取值用主色）。
    about_os_caption_.text = "系统版本";
    about_os_caption_.style = TextStyle::Caption;
    about_os_caption_.role = TextRole::Tertiary;
    about_os_value_.text = system_version();
    about_os_value_.style = TextStyle::Body;
    about_os_value_.role = TextRole::Primary;
    about_os_value_.weight = FontWeight::SemiBold;

    // 关于页：更新日志（版本号一列 + 说明自动换行）。
    changelog_caption_.text = "更新日志";
    changelog_caption_.style = TextStyle::Caption;
    changelog_caption_.role = TextRole::Tertiary;
    changelog_version_.assign(kChangelogCount, Label{});
    changelog_summary_.assign(kChangelogCount, Label{});
    for (int i = 0; i < kChangelogCount; ++i) {
        changelog_version_[static_cast<size_t>(i)].text = kChangelog[i].version;
        changelog_version_[static_cast<size_t>(i)].style = TextStyle::Body;
        changelog_version_[static_cast<size_t>(i)].role = TextRole::Primary;
        changelog_version_[static_cast<size_t>(i)].weight = FontWeight::SemiBold;
        changelog_summary_[static_cast<size_t>(i)].text =
            std::string(kChangelog[i].date) + " · " + kChangelog[i].summary;
        changelog_summary_[static_cast<size_t>(i)].style = TextStyle::Caption;
        changelog_summary_[static_cast<size_t>(i)].role = TextRole::Secondary;
        changelog_summary_[static_cast<size_t>(i)].wrap = true;
    }
}

void Gallery::set_viewport(float width, float height, float scale) {
    width_ = width;
    height_ = height;
    scale_ = scale;
}

void Gallery::set_page(Page page, double now) {
    page_ = page;
    nav_.set_selected(static_cast<int>(page), now, scale_);
    close_panels(now);
    focus_.clear();
    slider_active_ = -1;
    slider_focus_ = -1;
    slider_focus_visible_ = false;
    // 换页从顶部开始看。
    page_scroll_.bar.set_value(0.0);
    page_content_h_ = 0.0f;
}

void Gallery::toggle_theme(double now) {
    themes_.toggle();
    theme_dropdown_.selected = themes_.preference();
    (void)now;
}

void Gallery::set_theme_mode(bool dark) {
    themes_.set_system_dark(dark);
    themes_.set_preference(ThemeManager::kFollowSystem);
    theme_dropdown_.selected = themes_.preference();
}

void Gallery::debug_open(const std::string& which, double now) {
    (void)now;
    if (which == "theme") {
        theme_dropdown_.open = true;
        theme_dropdown_.panel.snap(1.0f);
        return;
    }
    if (which == "collapse") {
        nav_.expanded = false;
        nav_.width.snap(56.0f);
        return;
    }
    if (which.size() < 2) {
        return;
    }
    const int index = which[1] - '0';
    if (which[0] == 'd' && index >= 0 && index < static_cast<int>(dropdowns_.size())) {
        Dropdown& dropdown = dropdowns_[static_cast<size_t>(index)];
        dropdown.open = true;
        dropdown.panel.snap(1.0f);
        dropdown.hover_item = 0;
    } else if (which[0] == 'p' && index >= 0 &&
               index < static_cast<int>(placement_dropdowns_.size())) {
        Dropdown& dropdown = placement_dropdowns_[static_cast<size_t>(index)];
        dropdown.open = true;
        dropdown.panel.snap(1.0f);
    }
}

void Gallery::close_panels(double now) {
    const Theme& theme = themes_.theme();
    for (Dropdown& dropdown : dropdowns_) {
        dropdown.close(now, theme);
    }
    for (Dropdown& dropdown : placement_dropdowns_) {
        dropdown.close(now, theme);
    }
    theme_dropdown_.close(now, theme);
}

// ---------------------------------------------------------------- 布局
void Gallery::layout(double now) {
    const float s = scale_;
    const Theme& theme = themes_.theme();

    const float nav_w = std::clamp(nav_.width.value(now, theme.motion_text_box_focus,
                                                    Theme::focus_underline()),
                                   56.0f, 240.0f) *
                        s;
    title_bar_.layout(0.0f, 0.0f, width_, s);
    nav_.layout(0.0f, title_bar_.bar.h, nav_w, height_ - title_bar_.bar.h, s);

    const float view_top = title_bar_.bar.h;
    const float view_h = std::max(height_ - view_top, 0.0f);
    // 图标页自带视口，其余页面共用内容区滚动条。
    const bool page_scrolls = page_ != Page::Icons;
    if (page_scrolls) {
        page_scroll_.layout(nav_w, view_top, std::max(width_ - nav_w, 0.0f), view_h,
                            page_content_h_, s);
    }
    const float scroll_offset = page_scrolls ? page_scroll_.offset() : 0.0f;

    page_x_ = nav_w + kContentPadding * s;
    page_y_ = view_top + kContentPadding * s - scroll_offset;
    content_w_ = std::max(width_ - nav_w - kContentPadding * 2.0f * s, 0.0f);

    // 右上角主题下拉框贴内容区右上角。
    theme_dropdown_.measure(text_, theme, s);
    theme_dropdown_.place(width_ - 20.0f * s - theme_dropdown_.field.w,
                          title_bar_.bar.h + 16.0f * s);

    // 图标页：先按关键词过滤，标题说明里的命中数才是本帧的。
    if (page_ == Page::Icons) {
        update_icon_filter();
    }

    header_.set(page_title(), page_caption());    header_.layout(text_, theme, s, page_x_, page_y_, content_w_);
    const float top = header_.bottom() + kSectionGap * s;

    float content_bottom = top;
    switch (page_) {
        case Page::Home:
            content_bottom = layout_home(top, s);
            break;
        case Page::TextBox:
            content_bottom = layout_text_box(top, s);
            break;
        case Page::Button:
            content_bottom = layout_button(top, s);
            break;
        case Page::Dropdown:
            content_bottom = layout_dropdown(top, s);
            break;
        case Page::Toggle:
            content_bottom = layout_toggle(top, s);
            break;
        case Page::Slider:
            content_bottom = layout_slider(top, s);
            break;
        case Page::Fonts:
            content_bottom = layout_fonts(top, s);
            break;
        case Page::Icons:
            content_bottom = layout_icons(top, s);
            break;
        case Page::About:
            content_bottom = layout_about(top, s);
            break;
    }

    if (page_scrolls) {
        // 内容高度换算回未滚动的坐标系，下一帧用来夹紧滚动位置。
        page_content_h_ = std::max(
            content_bottom + scroll_offset + kContentPadding * s - view_top, view_h);
    } else {
        page_scroll_.bar.set_value(0.0);
    }

    // 参与事件的下拉面板只包含当前页可见的那几个。
    dropdowns_group_.clear();
    if (page_ == Page::Dropdown) {
        for (Dropdown& dropdown : dropdowns_) {
            dropdowns_group_.add(dropdown);
        }
        for (Dropdown& dropdown : placement_dropdowns_) {
            dropdowns_group_.add(dropdown);
        }
    }
    dropdowns_group_.add(theme_dropdown_);
}

float Gallery::layout_home(float top, float s) {
    const Theme& theme = themes_.theme();
    paragraph_.text = "这是一个 Fluent 风格的开源 C++ 控件库演示。";
    paragraph_.face = kFaceRegular;
    paragraph_.style = TextStyle::BodyLarge;
    paragraph_.role = TextRole::Secondary;
    paragraph_.wrap = true;
    paragraph_.layout(text_, theme, s, page_x_, top, content_w_);

    note_.text = "左侧导航使用 NavigationView，右侧内容区随选中项切换。所有颜色与动效均来自统一主题 token。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Body;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, paragraph_.rect.bottom() + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_text_box(float top, float s) {
    VStack stack;
    stack.reset(page_x_, top, content_w_, kSectionGap * s);
    float bottom = top;
    for (TextBox& box : boxes_) {
        box.measure(s);
        box.place(page_x_, stack.next(box.height));
        bottom = box.field.bottom();
    }
    return bottom;
}

float Gallery::layout_button(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    for (int row = 0; row < 2; ++row) {
        float x = page_x_;
        float row_h = 0.0f;
        for (int col = 0; col < 4; ++col) {
            Button& button = buttons_[static_cast<size_t>(row * 4 + col)];
            button.measure(text_, theme, s);
            button.place(x, y);
            x += button.rect.w + kRowGap * s;
            row_h = std::max(row_h, button.rect.h);
        }
        y += row_h + kRowGap * s;
    }

    note_.text = "已点击 " + std::to_string(button_clicks_) + " 次";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = false;
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_dropdown(float top, float s) {
    const Theme& theme = themes_.theme();
    const float gap = kSectionGap * s;

    float cell_w = 280.0f * s;
    float cell_h = 52.0f * s;
    if (!dropdowns_.empty()) {
        dropdowns_[0].measure(text_, theme, s);
        cell_w = dropdowns_[0].field.w;
        cell_h = dropdowns_[0].field.h;
    }

    Grid grid;
    grid.reset(page_x_, top, 2, cell_w, cell_h, gap, gap);
    for (size_t i = 0; i < dropdowns_.size(); ++i) {
        Dropdown& dropdown = dropdowns_[i];
        dropdown.measure(text_, theme, s);
        const Rect cell = grid.cell(static_cast<int>(i));
        dropdown.place(cell.x, cell.y);
    }

    const float after_first = top + 2.0f * (cell_h + gap);
    note_.text = "面板位置：上方 / 居中 / 下方";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = false;
    note_.layout(text_, theme, s, page_x_, after_first, content_w_);

    Grid placement_grid;
    placement_grid.reset(page_x_, note_.rect.bottom() + gap, 2, cell_w, cell_h, gap, gap);
    for (size_t i = 0; i < placement_dropdowns_.size(); ++i) {
        Dropdown& dropdown = placement_dropdowns_[i];
        dropdown.measure(text_, theme, s);
        const Rect cell = placement_grid.cell(static_cast<int>(i));
        dropdown.place(cell.x, cell.y);
    }

    footer_.text = "选中变更回调：" + (dropdown_notice_.empty() ? std::string("未选中") : dropdown_notice_);
    footer_.face = kFaceRegular;
    footer_.style = TextStyle::Caption;
    footer_.role = TextRole::Secondary;
    footer_.wrap = false;
    footer_.layout(text_, theme, s, page_x_,
                   note_.rect.bottom() + 2.0f * (cell_h + gap) + kSectionGap * s, content_w_);
    return footer_.rect.bottom();
}

float Gallery::layout_toggle(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    for (ToggleSwitch& toggle : toggles_) {
        const float label_width =
            text_width(text_, toggle.label.c_str(), kFaceRegular, theme.body.size * s);
        toggle.measure(label_width, theme, s);
        toggle.place(page_x_, y, s);
        y += toggle.rect.h + kRowGap * s;
    }
    return y;
}

float Gallery::layout_slider(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    const float track_x = page_x_ + kSliderLabelWidth * s;
    const float track_h = kSliderThumbRadius * 2.0f * s;
    for (SliderDemo& slider : sliders_) {
        slider.row = Rect{page_x_, y, content_w_, kSliderRowHeight * s};
        slider.track = Rect{track_x, y + (slider.row.h - track_h) * 0.5f, kSliderTrackWidth * s,
                            track_h};
        y += slider.row.h + kRowGap * s;
    }

    note_.text = "点击轨道直接跳转，拖动滑块连续调节；方向键 ±5%，Home / End 直达两端。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_fonts(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    for (int i = 0; i < kFontCardCount; ++i) {
        const size_t index = static_cast<size_t>(i);
        font_cards_[index].place(page_x_, y, content_w_, kFontCardHeight * s);
        font_meta_[index].layout(text_, theme, s, page_x_ + 12.0f * s, y + 12.0f * s,
                                 content_w_ - 24.0f * s);
        font_sample_[index].layout(text_, theme, s, page_x_ + 12.0f * s,
                                   font_meta_[index].rect.bottom() + 4.0f * s, 0.0f);
        y += (kFontCardHeight + kFontCardGap) * s;
    }
    y -= kFontCardGap * s;

    // 标签控件演示：说明一行，下面逐条按各自字号 / 字重 / 斜体排版。
    y += kSectionGap * s;
    label_demo_caption_.layout(text_, theme, s, page_x_, y, content_w_);
    y = label_demo_caption_.rect.bottom() + kRowGap * s;
    for (Label& label : label_demo_) {
        label.layout(text_, theme, s, page_x_, y, 0.0f);
        y += label.rect.h + kRowGap * s;
    }
    return y - kRowGap * s;
}

void Gallery::update_icon_filter() {
    const std::string needle = to_lower_ascii(icon_search_.text);
    icon_matches_.clear();
    for (int i = 0; i < icons::kIconSourceCount; ++i) {
        if (name_contains(icons::name_of(i), needle)) {
            icon_matches_.push_back(i);
        }
    }
}

float Gallery::layout_icons(float top, float s) {
    const Theme& theme = themes_.theme();

    // 搜索框在视口上方，右侧图标为内嵌放大镜。
    icon_search_.measure(s);
    icon_search_.place(page_x_, top);

    const int count = static_cast<int>(icon_matches_.size());
    const int rows = (count + kIconColumns - 1) / kIconColumns;
    const float cell_h = kIconCellHeight * s;
    const float row_gap = kIconsRowGap * s;
    const float content_h =
        rows > 0 ? static_cast<float>(rows) * (cell_h + row_gap) - row_gap : 0.0f;

    const float view_top = icon_search_.field.bottom() + kRowGap * s;
    const float available = std::max(height_ - view_top - kContentPadding * s, 120.0f * s);
    icons_view_.layout(page_x_, view_top, content_w_,
                       std::min(kIconsViewportHeight * s, available), content_h, s);

    // 关键词变化后把滚动位置拉回顶部。
    if (icon_search_.text != icon_filter_source_) {
        icon_filter_source_ = icon_search_.text;
        icons_view_.bar.set_value(0.0);
    }

    const Rect content = icons_view_.content_rect();
    const float gap = kTileGap * s;
    const float cell_w = std::max((content.w - gap * 2.0f) / 3.0f, 0.0f);

    for (IconTile& tile : icon_tiles_) {
        tile.visible = false;
    }

    Grid grid;
    grid.reset(content.x, content.y, kIconColumns, cell_w, cell_h, gap, row_gap);
    const float offset = icons_view_.offset();
    for (int i = 0; i < count; ++i) {
        IconTile& tile = icon_tiles_[static_cast<size_t>(icon_matches_[static_cast<size_t>(i)])];
        const Rect cell = grid.cell(i);
        const float y = cell.y - offset;
        tile.place(cell.x, y, cell_w, cell_h, s);
        tile.visible = y + cell_h > content.y && y < content.bottom();
    }

    note_.text = "没有匹配的图标，换个关键词试试";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Body;
    note_.role = TextRole::Tertiary;
    note_.wrap = false;
    note_.layout(text_, theme, s, page_x_, view_top + 8.0f * s, 0.0f);
    return icons_view_.rect.bottom();
}

float Gallery::layout_about(float top, float s) {
    const Theme& theme = themes_.theme();
    paragraph_.text =
        "AetherUI 是一个 MIT 协议、可商用的开源 UI 库，定位为 Linux 可用的 Fluent 风格控件库。";
    paragraph_.face = kFaceRegular;
    paragraph_.style = TextStyle::BodyLarge;
    paragraph_.role = TextRole::Secondary;
    paragraph_.wrap = true;
    paragraph_.layout(text_, theme, s, page_x_, top, content_w_);

    // 系统版本：说明固定宽度一列，取值跟在后面。
    const float row_y = paragraph_.rect.bottom() + kSectionGap * s;
    about_os_caption_.layout(text_, theme, s, page_x_, row_y, 0.0f);
    about_os_value_.layout(text_, theme, s, page_x_ + kInfoLabelWidth * s, row_y, 0.0f);

    note_.text = "Rendering: SDL3 + self-written CPU rasterizer · C++20 · MIT License";
    note_.face = kFaceMono;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Tertiary;
    note_.wrap = false;

    // 更新日志：标题 + 每行版本号与说明。
    float y = about_os_value_.rect.bottom() + kSectionGap * s;
    changelog_caption_.layout(text_, theme, s, page_x_, y, 0.0f);
    y = changelog_caption_.rect.bottom() + kRowGap * s;
    for (size_t i = 0; i < changelog_version_.size(); ++i) {
        changelog_version_[i].layout(text_, theme, s, page_x_, y, 0.0f);
        changelog_summary_[i].layout(text_, theme, s, page_x_ + kInfoLabelWidth * s, y,
                                     content_w_ - kInfoLabelWidth * s);
        y = std::max(changelog_version_[i].rect.bottom(), changelog_summary_[i].rect.bottom()) +
            kRowGap * s;
    }
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

// ---------------------------------------------------------------- 绘制
void Gallery::draw(Surface& surface, double now) {
    layout(now);

    Painter painter(surface);
    const Theme& theme = themes_.theme();
    painter.fill_rect(Rect{0.0f, 0.0f, static_cast<float>(surface.width()),
                           static_cast<float>(surface.height())},
                      theme.solid_background_base);

    const Context ctx{painter, text_, theme, scale_, now, theme.dark};

    // 内容区（标题栏下方、导航右侧）。
    const Rect content_area{nav_.rect.right(), title_bar_.bar.h, width_ - nav_.rect.right(),
                            height_ - title_bar_.bar.h};
    painter.set_clip(intersect(surface.bounds(), cover(content_area)));
    if (page_ == Page::Icons) {
        draw_page(ctx);
    } else {
        // 页面内容随滚动条平移，超出视口的部分裁掉。
        const Recti page_clip = page_scroll_.begin_clip(ctx);
        draw_page(ctx);
        page_scroll_.end_clip(ctx, page_clip);
    }
    dropdowns_group_.draw_panels(ctx);
    if (page_ != Page::Icons) {
        page_scroll_.draw_bar(ctx);
    }
    painter.set_clip(surface.bounds());

    // 导航、标题栏在内容之上。
    nav_.draw(ctx);
    title_bar_.draw(ctx);

    // 右上角主题下拉框位于最顶层。
    const Recti saved = painter.clip();
    painter.set_clip(cover(content_area));
    theme_dropdown_.draw_field(ctx);
    painter.set_clip(saved);
}

void Gallery::draw_page(const Context& ctx) {
    header_.draw(ctx);
    switch (page_) {
        case Page::Home:
            paragraph_.draw(ctx);
            note_.draw(ctx);
            break;
        case Page::TextBox:
            for (const TextBox& box : boxes_) {
                box.draw(ctx);
            }
            break;
        case Page::Button:
            for (const Button& button : buttons_) {
                button.draw(ctx);
            }
            note_.draw(ctx);
            break;
        case Page::Dropdown:
            for (const Dropdown& dropdown : dropdowns_) {
                dropdown.draw_field(ctx);
            }
            note_.draw(ctx);
            for (const Dropdown& dropdown : placement_dropdowns_) {
                dropdown.draw_field(ctx);
            }
            footer_.draw(ctx);
            break;
        case Page::Toggle:
            for (const ToggleSwitch& toggle : toggles_) {
                toggle.draw(ctx);
            }
            break;
        case Page::Slider:
            draw_sliders(ctx);
            note_.draw(ctx);
            break;
        case Page::Fonts:
            for (int i = 0; i < kFontCardCount; ++i) {
                const size_t index = static_cast<size_t>(i);
                font_cards_[index].draw(ctx);
                font_meta_[index].draw(ctx);
                font_sample_[index].draw(ctx);
            }
            label_demo_caption_.draw(ctx);
            for (const Label& label : label_demo_) {
                label.draw(ctx);
            }
            break;
        case Page::Icons:
            draw_icons(ctx);
            break;
        case Page::About:
            paragraph_.draw(ctx);
            about_os_caption_.draw(ctx);
            about_os_value_.draw(ctx);
            changelog_caption_.draw(ctx);
            for (size_t i = 0; i < changelog_version_.size(); ++i) {
                changelog_version_[i].draw(ctx);
                changelog_summary_[i].draw(ctx);
            }
            note_.draw(ctx);
            break;
    }
}

void Gallery::draw_icons(const Context& ctx) {
    icon_search_.draw(ctx);
    if (icon_matches_.empty()) {
        note_.draw(ctx);
    }

    const Recti saved = icons_view_.begin_clip(ctx);
    for (const IconTile& tile : icon_tiles_) {
        if (tile.visible) {
            tile.draw(ctx);
        }
    }
    icons_view_.end_clip(ctx, saved);
    icons_view_.draw_bar(ctx);
}

void Gallery::draw_sliders(const Context& ctx) const {
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const double now = ctx.now;
    Painter& painter = ctx.painter;

    const float track_h = kSliderTrackHeight * s;
    const float track_radius = track_h * 0.5f;
    const float thumb_radius = kSliderThumbRadius * s;
    const float label_size = theme.body.size * s;
    const float label_line = theme.body.line_height * s;
    const float value_size = theme.caption.size * s;
    const float value_line = theme.caption.line_height * s;
    const float value_x =
        page_x_ + (kSliderLabelWidth + kSliderTrackWidth + kSliderValueGap) * s;

    for (size_t i = 0; i < sliders_.size(); ++i) {
        const SliderDemo& slider = sliders_[i];
        const float value = slider.position.value(now, kSliderHoverDuration, theme.easing);
        const float cy = slider.track.y + slider.track.h * 0.5f;
        const float center_x = slider.track.x + slider.track.w * value;
        const float opacity = slider.disabled ? 0.55f : 1.0f;

        // 轨道：整条中性灰，已选中段覆盖强调色。
        const Rect rail{slider.track.x, cy - track_h * 0.5f, slider.track.w, track_h};
        const Color rail_color = slider.disabled ? theme.slider_disabled
                                                 : with_alpha(theme.slider_track_fill,
                                                              theme.slider_track_fill.a * opacity);
        painter.fill_round_rect(rail, track_radius, rail_color);
        const Color value_fill =
            slider.disabled ? theme.slider_disabled : theme.slider_track_value;
        if (center_x - rail.x > 0.5f) {
            const Rect filled{rail.x, rail.y, center_x - rail.x, rail.h};
            painter.fill_round_rect(filled, track_radius, with_alpha(value_fill, opacity));
        }

        // 手柄：外圈细阴影 + 外环（深色主题深灰 / 浅色主题白色）+ 内部 token 色圆点。
        // 悬停 / 按下时外环与阴影都不动，只有中央圆点变大。
        const Rect thumb{center_x - thumb_radius, cy - thumb_radius, thumb_radius * 2.0f,
                         thumb_radius * 2.0f};
        painter.draw_shadow(thumb, thumb_radius,
                            with_alpha(theme.shadow_control_rest.color,
                                       theme.shadow_control_rest.color.a * opacity),
                            theme.shadow_control_rest.sigma() * s,
                            theme.shadow_control_rest.dx * s,
                            theme.shadow_control_rest.dy * s);
        painter.fill_round_rect(thumb, thumb_radius,
                                with_alpha(theme.slider_thumb_fill, opacity));
        // 悬停放大到 14、按下缩到 10（一次补间完成，带轻微过冲）。
        const float dot_radius = slider.dot.value(now, kSliderDotDuration, kSliderDotCurve) * s;
        painter.fill_circle(center_x, cy, dot_radius, with_alpha(value_fill, opacity));

        // 左侧说明 + 右侧数值。
        const Color label_ink = slider.disabled ? theme.text_disabled : theme.text_primary;
        draw_text(painter, ctx.text, slider.label.c_str(), kFaceRegular, label_size, label_line,
                  slider.row.x, cy - label_line * 0.5f, label_ink);
        if (slider.show_value) {
            const std::string text =
                std::to_string(static_cast<int>(std::lround(value * 100.0f))) + "%";
            draw_text(painter, ctx.text, text.c_str(), kFaceRegular, value_size, value_line,
                      value_x, cy - value_line * 0.5f,
                      slider.disabled ? theme.text_disabled : theme.text_secondary);
        }

        // 键盘焦点：只有键盘操作过才画 2px 圆角框。
        if (!slider.disabled && slider_focus_visible_ && slider_focus_ == static_cast<int>(i)) {
            const Rect focus{slider.track.x - 12.0f * s, cy - 12.0f * s,
                             slider.track.w + 24.0f * s, 24.0f * s};
            painter.stroke_round_rect(focus, theme.radius_small * s,
                                      theme.focus_thickness * s, theme.focus_stroke_outer);
        }
    }
}

bool Gallery::slider_hit(const SliderDemo& slider, float x, float y) const {
    // 命中区域比行高再放宽一圈，指针轻微漂移时不至于立刻丢掉悬停态。
    const float pad_x = 12.0f * scale_;
    const float pad_y = 10.0f * scale_;
    const Rect area{slider.track.x - pad_x, slider.row.y - pad_y,
                    slider.track.w + pad_x * 2.0f, slider.row.h + pad_y * 2.0f};
    return area.contains(x, y);
}

void Gallery::slider_track_pointer(int index, float x) {
    SliderDemo& slider = sliders_[static_cast<size_t>(index)];
    float value =
        std::clamp((x - slider.track.x) / std::max(slider.track.w, 1.0f), 0.0f, 1.0f);
    // 有步进时拖动过程就逐格跳，而不是松手才吸附。
    if (slider.step > 0.0f) {
        value = std::clamp(std::round(value / slider.step) * slider.step, 0.0f, 1.0f);
    }
    slider.value = value;
    slider.position.snap(value);
}

void Gallery::refresh_slider_dot(size_t index, double now) {
    SliderDemo& slider = sliders_[index];
    float radius = kSliderThumbDotRadius;
    if (slider.hovered) {
        radius += 1.0f;
    }
    if (slider_active_ == static_cast<int>(index)) {
        // 按下时缩小（直径 10）。
        radius = 5.0f;
    }
    slider.dot.retarget(radius, now, kSliderDotDuration, kSliderDotCurve);
}

bool Gallery::handle_slider_event(const Event& event, const UiContext& ui) {
    if (event.type == Event::Type::MouseMove) {
        for (size_t i = 0; i < sliders_.size(); ++i) {
            SliderDemo& slider = sliders_[i];
            // 拖动中始终保持悬停态：指针拖到轨道两端外时圆点不会缩回去。
            const bool inside = !slider.disabled && (slider_active_ == static_cast<int>(i) ||
                                                     slider_hit(slider, event.x, event.y));
            if (slider.hovered == inside) {
                continue;
            }
            slider.hovered = inside;
            refresh_slider_dot(i, ui.now);
        }
        if (slider_active_ >= 0) {
            slider_track_pointer(slider_active_, event.x);
            return true;
        }
        return false;
    }

    if (event.type == Event::Type::MouseDown && event.key == 1) {
        int hit = -1;
        for (size_t i = 0; i < sliders_.size(); ++i) {
            if (!sliders_[i].disabled && slider_hit(sliders_[i], event.x, event.y)) {
                hit = static_cast<int>(i);
                break;
            }
        }
        slider_focus_ = hit;
        // 鼠标点击不显示键盘焦点框。
        slider_focus_visible_ = false;
        if (hit < 0) {
            return false;
        }
        slider_active_ = hit;
        sliders_[static_cast<size_t>(hit)].hovered = true;
        refresh_slider_dot(static_cast<size_t>(hit), ui.now);
        slider_track_pointer(hit, event.x);
        return true;
    }

    if (event.type == Event::Type::MouseUp && event.key == 1 && slider_active_ >= 0) {
        const int index = slider_active_;
        slider_active_ = -1;
        // 松手瞬间不重判悬停：指针通常还在滑块附近，保持悬停态回到 14，
        // 之后由 MouseMove 按真实位置修正，避免"松手就缩小"。
        refresh_slider_dot(static_cast<size_t>(index), ui.now);
        return true;
    }
    return false;
}

std::string Gallery::page_title() const {
    switch (page_) {
        case Page::Home:
            return "欢迎使用 AetherUI";
        case Page::TextBox:
            return "输入框";
        case Page::Button:
            return "按钮";
        case Page::Dropdown:
            return "下拉框";
        case Page::Toggle:
            return "开关";
        case Page::Slider:
            return "滑块";
        case Page::Fonts:
            return "字体";
        case Page::Icons:
            return "图标";
        case Page::About:
            return "关于 AetherUI";
    }
    return std::string();
}

std::string Gallery::page_caption() const {
    switch (page_) {
        case Page::Home:
            return std::string();
        case Page::TextBox:
            return "TextBox · 圆角 6 · 内边距 12 / 10 · Elevation 1 · 自定义右侧图标点击 " +
                   std::to_string(boxes_[kBoxIcon].right_clicks) + " 次";
        case Page::Button:
            return "Button · Primary / Standard · 图标 / 文字 / 禁用 · 四态（Normal / "
                   "PointerOver / Pressed / Disabled）· 自动内容尺寸 + 最小高度兜底";
        case Page::Dropdown:
            return "Dropdown × 7 · 4 个菜单项组合 + 3 种面板位置（上方 / 居中 / 下方）";
        case Page::Toggle:
            return "ToggleSwitch · 点击切换 · 按住滑块拖拽实时跟随，松开后按轨道中点吸附 · 拖拽放大 "
                   "/ 回弹 · 禁用态不可交互";
        case Page::Slider:
            return "Slider · 轨道 4 / 圆角 2 · 滑块直径 20 · 悬停与按下扩散 · 点击跳转 / 拖拽跟随 / "
                   "方向键 / 步进吸附";
        case Page::Fonts:
            return "Fonts · 库内嵌字体直接调用，示例文本按对应字体族与字重渲染";
        case Page::Icons: {
            if (!icon_search_.text.empty()) {
                return "Icons · 搜索「" + icon_search_.text + "」命中 " +
                       std::to_string(icon_matches_.size()) + " / " +
                       std::to_string(icons::kIconSourceCount) + " 个图标";
            }
            std::string caption = "Icons · 内置 " + std::to_string(icons::kIconSourceCount) +
                                  " 个图标（icons::ALL 可直接遍历扩展）· ";
            if (copied_icon_ >= 0) {
                caption += std::string("已复制：") + icons::name_of(copied_icon_);
            } else {
                caption += "点击复制可写入图标常量名";
            }
            return caption;
        }
        case Page::About:
            return std::string();
    }
    return std::string();
}

// ---------------------------------------------------------------- 事件
void Gallery::handle_event(const Event& event, Window& window, double now) {
    now_ = now;
    host_.bind(&window);
    const UiContext ui{text_, themes_.theme(), scale_, now, themes_.dark(), &host_};

    switch (event.type) {
        case Event::Type::Resize:
            width_ = static_cast<float>(event.width);
            height_ = static_cast<float>(event.height);
            break;
        case Event::Type::SystemTheme:
            // 系统切换深浅色：只有「跟随系统」时才跟着变，手动选择不受影响。
            themes_.handle_event(event);
            theme_dropdown_.selected = themes_.preference();
            break;
        case Event::Type::WindowState:
            // 系统贴边吸附等非按钮途径改变最大化状态时，同步窗口按钮图标。
            title_bar_.maximized = event.maximized;
            break;
        default:
            break;
    }

    if (title_bar_.handle_event(event, ui)) {
        return;
    }
    if (event.type == Event::Type::KeyDown && event.key == SDLK_ESCAPE) {
        window.request_close();
        return;
    }
    nav_.handle_event(event, ui);
    dropdowns_group_.handle_event(event, ui);

    if (event.type == Event::Type::MouseDown) {
        focus_.press(event);
    }
    focus_.handle_event(event, ui);

    // 滑块页：方向键调整当前焦点滑块（Home / End 直达两端）。
    if (page_ == Page::Slider && slider_focus_ >= 0 && event.type == Event::Type::KeyDown) {
        SliderDemo& slider = sliders_[static_cast<size_t>(slider_focus_)];
        const float step = slider.step > 0.0f ? slider.step : kSliderKeyStep;
        float target = slider.value;
        bool handled = true;
        switch (event.key) {
            case SDLK_LEFT:
            case SDLK_DOWN:
                target -= step;
                break;
            case SDLK_RIGHT:
            case SDLK_UP:
                target += step;
                break;
            case SDLK_HOME:
                target = 0.0f;
                break;
            case SDLK_END:
                target = 1.0f;
                break;
            default:
                handled = false;
                break;
        }
        if (handled) {
            target = std::clamp(target, 0.0f, 1.0f);
            if (slider.step > 0.0f) {
                target = std::clamp(std::round(target / step) * step, 0.0f, 1.0f);
            }
            slider.value = target;
            slider.position.retarget(target, now, kSliderHoverDuration, ui.theme.easing);
            // 键盘操作才显示焦点框。
            slider_focus_visible_ = true;
            return;
        }
    }

    if (is_pointer_event(event) && page_ != Page::Icons) {
        // 内容区滚动条先拿事件：滚轮被吃掉或正在拖动的滑块都要截住。
        const bool used = page_scroll_.handle_event(event, ui);
        if (used && (event.type == Event::Type::Wheel || page_scroll_.bar.dragging)) {
            return;
        }
    }

    if (is_pointer_event(event)) {
        switch (page_) {
            case Page::TextBox:
                forward_events(boxes_, event, ui);
                break;
            case Page::Button:
                forward_events(buttons_, event, ui);
                break;
            case Page::Toggle:
                forward_events(toggles_, event, ui);
                break;
            case Page::Slider:
                handle_slider_event(event, ui);
                break;
            case Page::Icons:
                icon_search_.handle_event(event, ui);
                forward_events(icon_tiles_, event, ui);
                icons_view_.handle_event(event, ui);
                break;
            default:
                break;
        }
    }

    if (event.type == Event::Type::MouseDown) {
        focus_.sync_ime(ui);
    }
}

}  // namespace aether
