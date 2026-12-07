#include "app/gallery.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include <SDL3/SDL.h>

#include "platform/clipboard.h"
#include "ui/icons.h"
#include "platform/distro.h"
#include "ui/layout.h"

namespace aether {
namespace {

// 输入框页在 `boxes_` 中的下标。
constexpr int kBoxText = 0;
constexpr int kBoxNumeric = 1;
constexpr int kBoxDisabled = 2;
constexpr int kBoxIcon = 3;

/// 图标格子的最小宽度（逻辑点）：列数按可用宽度自适应，窗口变宽就多排几列。
constexpr float kIconMinCellWidth = 240.0f;
constexpr float kIconsRowGap = 12.0f;
constexpr float kIconCellHeight = 88.0f;
constexpr float kTileGap = 8.0f;
constexpr float kFontCardHeight = 70.0f;
constexpr float kFontCardGap = 8.0f;
constexpr float kRowGap = 12.0f;
/// 关于页「信息行」左侧说明列的宽度（逻辑点）。
constexpr float kInfoLabelWidth = 88.0f;

// 关于页的更新日志由 app/changelog 提供：启动时先显示内置条目，远端拉到了再替换。

// 滑块演示的排版：说明列与轨道宽度（控件内部的尺寸见 ui/slider.cpp）。
constexpr float kSliderLabelWidth = 120.0f;
constexpr float kSliderTrackWidth = 320.0f;

/// 单选框演示的横向间距。
constexpr float kRadioGap = 32.0f;

/// 画板演示的绘图区高度。
constexpr float kCanvasHeight = 320.0f;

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
    // 更新日志先显示内置条目，后台线程去仓库拉一份最新的换上来。
    changelog_feed_.start();
    title_bar_.title = title;
    title_bar_.icon = icon;
}

void Gallery::build_widgets() {
    icon_home_ = icons::index_of("HOME");
    icon_cursor_ = icons::index_of("CURSOR");
    icon_number_ = icons::index_of("ARROW_SORT");
    icon_control_button_ = icons::index_of("CONTROL_BUTTON");
    icon_chevron_down_ = icons::index_of("CHEVRON_DOWN");
    icon_toggle_ = icons::index_of("TOGGLE");
    icon_check_ = icons::index_of("CHECKMARK");
    icon_radio_ = icons::index_of("CHECKMARK_CIRCLE");
    icon_slider_ = icons::index_of("FILTER");
    icon_progress_ = icons::index_of("ARROW_TRENDING");
    icon_canvas_ = icons::index_of("EDIT");
    icon_text_font_ = icons::index_of("TEXT_FONT");
    icon_grid_ = icons::index_of("GRID");
    icon_info_ = icons::index_of("INFO");
    icon_copy_ = icons::index_of("COPY");
    icon_dismiss_ = icons::index_of("DISMISS");

    const Theme& theme = themes_.theme();

    // ---- 导航：13 个主条目 + 「关于」固定底部 ----
    const struct {
        const char* label;
        int icon;
    } nav_specs[14] = {
        {"主页", icon_home_},           {"输入框", icon_cursor_},
        {"数字框", icon_number_},       {"按钮", icon_control_button_},
        {"下拉框", icon_chevron_down_}, {"开关", icon_toggle_},
        {"复选", icon_check_},          {"单选", icon_radio_},
        {"滑块", icon_slider_},         {"加载条", icon_progress_},
        {"画板", icon_canvas_},         {"字体", icon_text_font_},
        {"图标", icon_grid_},           {"关于", icon_info_},
    };
    for (int i = 0; i < 13; ++i) {
        NavItem item;
        item.label = nav_specs[i].label;
        item.icon = nav_specs[i].icon;
        nav_.items.push_back(item);
    }
    NavItem about;
    about.label = nav_specs[13].label;
    about.icon = nav_specs[13].icon;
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

    // ---- 数字框：整数 / 小数 / 大步长 / 禁用 ----
    number_boxes_.assign(4, NumberBox{});
    number_boxes_[0].mode = NumberMode::Integer;
    number_boxes_[0].min_value = -100.0;
    number_boxes_[0].max_value = 100.0;
    number_boxes_[0].step = 1.0;
    number_boxes_[0].placeholder = "整数 -100 ~ 100 · 步进 1";
    number_boxes_[0].base_value = 0.0;
    number_boxes_[0].default_value = 42.0;
    number_boxes_[0].set_value(42.0);
    number_boxes_[1].mode = NumberMode::Decimal;
    number_boxes_[1].min_value = -100.0;
    number_boxes_[1].max_value = 100.0;
    number_boxes_[1].step = 0.5;
    number_boxes_[1].placeholder = "小数 -100 ~ 100 · 步进 0.5";
    number_boxes_[1].base_value = 0.0;
    number_boxes_[1].default_value = -12.5;
    number_boxes_[1].set_value(-12.5);
    number_boxes_[2].mode = NumberMode::Integer;
    number_boxes_[2].min_value = 0.0;
    number_boxes_[2].max_value = 1000.0;
    number_boxes_[2].step = 10.0;
    number_boxes_[2].placeholder = "整数 0 ~ 1000 · 步进 10";
    number_boxes_[2].base_value = 100.0;
    number_boxes_[2].default_value = 300.0;
    number_boxes_[2].set_value(300.0);
    number_boxes_[3].mode = NumberMode::Integer;
    number_boxes_[3].min_value = 0.0;
    number_boxes_[3].max_value = 100.0;
    number_boxes_[3].step = 5.0;
    number_boxes_[3].placeholder = "禁用状态";
    number_boxes_[3].base_value = 0.0;
    number_boxes_[3].default_value = 60.0;
    number_boxes_[3].set_value(60.0);
    number_boxes_[3].disabled = true;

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

    // ---- 开关 ----
    toggles_[0].label = "启用状态";
    toggles_[0].set_default_on(true);
    toggles_[1].label = "禁用状态";
    toggles_[1].set_default_on(true);
    toggles_[1].disabled = true;

    // ---- 单选：一组三个（互斥）+ 两个禁用示例 ----
    radios_.assign(5, RadioButton{});
    radios_[0].label = "运行中";
    radios_[1].label = "已暂停";
    radios_[2].label = "已停止";
    radios_[3].label = "禁用（未选中）";
    radios_[3].disabled = true;
    radios_[4].label = "禁用（已选中）";
    radios_[4].disabled = true;
    radios_[4].set_default_checked(true);
    radios_[0].set_default_checked(true);
    for (int i = 0; i < 3; ++i) {
        radios_[static_cast<size_t>(i)].on_select = [this, i]() {
            // 组内互斥由使用方维护：选中自己，其余全部取消。
            for (int k = 0; k < 3; ++k) {
                if (k != i) {
                    radios_[static_cast<size_t>(k)].set_checked(false, now_);
                }
            }
        };
    }

    // ---- 复选框：未选 / 已选 / 三态不确定 + 两个禁用示例 ----
    checks_.assign(5, CheckBox{});
    checks_[0].label = "未选中";
    checks_[1].label = "已勾选";
    checks_[1].set_default_state(CheckState::Checked);
    checks_[2].label = "不确定（三态）";
    checks_[2].three_state = true;
    checks_[2].set_default_state(CheckState::Indeterminate);
    checks_[3].label = "禁用（未选中）";
    checks_[3].disabled = true;
    checks_[4].label = "禁用（已勾选）";
    checks_[4].disabled = true;
    checks_[4].set_default_state(CheckState::Checked);

    // ---- 滑块：默认 / 显示数值 / 步进 10% / 禁用 ----
    sliders_.assign(4, Slider{});
    sliders_[0].label = "默认";
    sliders_[1].label = "显示当前值";
    sliders_[1].show_value = true;
    sliders_[2].label = "步进 10%";
    sliders_[2].step = 0.1f;
    sliders_[2].show_value = true;
    sliders_[3].label = "禁用";
    sliders_[3].show_value = true;
    sliders_[3].disabled = true;
    const float slider_values[] = {0.4f, 0.65f, 0.3f, 0.5f};
    for (size_t i = 0; i < sliders_.size(); ++i) {
        Slider& slider = sliders_[i];
        slider.track_width = kSliderTrackWidth;
        slider.set_default_value(slider_values[i]);
    }

    // ---- 加载条：单条演示，右侧单选切换状态 ----
    progress_bar_.value = 0.45f;
    progress_bar_.indeterminate = true;  // 运行中连续循环，暂停 / 错误定格
    progress_bar_.track_width = kSliderTrackWidth;
    progress_state_caption_.text = "加载条状态";
    progress_state_caption_.style = TextStyle::Caption;
    progress_state_caption_.role = TextRole::Secondary;
    progress_states_.assign(3, RadioButton{});
    const char* state_names[3] = {"运行中", "暂停", "错误"};
    for (int i = 0; i < 3; ++i) {
        RadioButton& radio = progress_states_[static_cast<size_t>(i)];
        radio.label = state_names[i];
        radio.set_default_checked(i == 0);
        radio.on_select = [this, i]() {
            for (int k = 0; k < 3; ++k) {
                if (k != i) {
                    progress_states_[static_cast<size_t>(k)].set_checked(false, now_);
                }
            }
            progress_bar_.set_state(static_cast<ProgressState>(i), now_);
        };
    }

    // ---- 画板：画布只提供绘制接口，工具全部由现有控件拼装 ----
    canvas_.radius = theme.radius_card;
    canvas_.set_brush_width(3.0f);
    canvas_palette_ = {
        color_hex(0x1B1B1B), color_hex(0xFFFFFF), color_hex(0xE53935),
        color_hex(0xFB8C00), color_hex(0x43A047), color_hex(0x1E88E5),
    };
    canvas_colors_.resize(canvas_palette_.size());
    for (size_t i = 0; i < canvas_palette_.size(); ++i) {
        ColorButton& button = canvas_colors_[i];
        button.color = canvas_palette_[i];
        button.shape = ColorButtonShape::Circle;
        button.size = 26.0f;
        button.selected = i == 0;
        button.on_click = [this, i]() {
            canvas_color_index_ = static_cast<int>(i);
            for (size_t k = 0; k < canvas_colors_.size(); ++k) {
                canvas_colors_[k].selected = k == i;
            }
            canvas_.set_brush_color(canvas_palette_[i]);
            canvas_eraser_.set_on(false, now_, themes_.theme());
        };
    }
    canvas_.set_brush_color(canvas_palette_[0]);

    canvas_clear_.label = "清空";
    canvas_clear_.on_click = [this]() { canvas_.clear(); };
    canvas_undo_.label = "撤销";
    canvas_undo_.on_click = [this]() { canvas_.undo(); };
    canvas_eraser_.label = "橡皮";
    canvas_width_.label = "笔粗";
    canvas_width_.track_width = 200.0f;
    canvas_width_.set_default_value(0.1f);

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
        sample.lock_face = true;
        sample.style = TextStyle::Body;
        sample.role = TextRole::Primary;
        sample.size = 20.0f;
        sample.line_height = 26.0f;
    }

    // ---- 字体页：标签控件演示（字号 / 字重 / 斜体 / 颜色）----
    label_demo_caption_.text = "Label 控件：可指定字体、字号、字重、斜体与颜色";
    label_demo_caption_.style = TextStyle::Caption;
    label_demo_caption_.role = TextRole::Secondary;

    label_demo_.clear();
    const struct {
        const char* text;
        float size;
        FontWeight weight;
        bool italic;
        TextRole role;
    } demo_specs[] = {
        {"Label · 14 · Regular · Primary", 14.0f, FontWeight::Regular, false, TextRole::Primary},
        {"Label · 20 · SemiBold · Accent", 20.0f, FontWeight::SemiBold, false, TextRole::Accent},
        {"Label · 16 · Light · Secondary", 16.0f, FontWeight::Light, false, TextRole::Secondary},
        {"Label · 18 · Italic（合成斜体）", 18.0f, FontWeight::Regular, true, TextRole::Primary},
    };
    for (const auto& spec : demo_specs) {
        Label label;
        label.text = spec.text;
        label.size = spec.size;
        label.weight = spec.weight;
        // 示例自带字重：显式给字体，才能真的看到 Light / SemiBold 的差异。
        label.face = spec.weight == FontWeight::Light      ? kFaceLight
                     : spec.weight == FontWeight::SemiBold ? kFaceSemiBold
                                                           : -1;
        label.lock_face = true;
        label.italic = spec.italic;
        label.role = spec.role;
        label.style = TextStyle::Body;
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
    changelog_ = builtin_changelog();
    apply_changelog(changelog_.entries);

    // 关于页：检查更新（按钮 + 右侧结果，初始显示当前版本）。
    update_check_.label = "检查更新";
    update_check_.on_click = [this] {
        checking_update_ = true;
        update_result_.text = "正在检查更新…";
        if (!changelog_feed_.start()) {
            // 没有可用的 HTTP 客户端：直接用已有数据比对。
            finish_update_check();
        }
    };
    update_result_.style = TextStyle::Caption;
    update_result_.role = TextRole::Secondary;
    update_result_.text = std::string("当前版本 ") + app_version();
}

void Gallery::finish_update_check() {
    checking_update_ = false;
    if (changelog_.latest.empty()) {
        update_result_.text = "无法检查更新";
        return;
    }
    // 只比对版本号：远端的 latest 比当前新就提示更新。
    update_result_.text = version_is_newer(changelog_.latest, app_version())
                              ? "发现新版本 " + changelog_.latest + "（当前 " +
                                    app_version() + "）"
                              : std::string("已是最新版本 ") + app_version();
}

void Gallery::apply_changelog(const std::vector<ChangelogEntry>& entries) {
    changelog_version_.assign(entries.size(), Label{});
    changelog_summary_.assign(entries.size(), Label{});
    for (size_t i = 0; i < entries.size(); ++i) {
        changelog_version_[i].text = entries[i].version;
        changelog_version_[i].style = TextStyle::Body;
        changelog_version_[i].role = TextRole::Primary;
        changelog_version_[i].weight = FontWeight::SemiBold;
        // 日期可能缺省，避免留下开头的「 · 」。
        changelog_summary_[i].text = entries[i].date.empty()
                                         ? entries[i].summary
                                         : entries[i].date + " · " + entries[i].summary;
        changelog_summary_[i].style = TextStyle::Caption;
        changelog_summary_[i].role = TextRole::Secondary;
        changelog_summary_[i].wrap = true;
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
    refresh_focus_targets();
    // 换页从顶部开始看。
    page_scroll_.bar.set_value(0.0);
    page_content_h_ = 0.0f;
}

void Gallery::refresh_focus_targets() {
    // 只登记当前页面的可聚焦控件。其他页面的控件还在内存里，但布局停在上次访问时，
    // 参与命中就会出现「点在输入框里、焦点却给了别页的滑块」，键盘输入时好时坏。
    focus_.reset();
    switch (page_) {
        case Page::TextBox:
            for (TextBox& box : boxes_) {
                focus_.add(&box);
            }
            break;
        case Page::Number:
            for (NumberBox& box : number_boxes_) {
                focus_.add(&box);
            }
            break;
        case Page::Check:
            for (CheckBox& check : checks_) {
                focus_.add(&check);
            }
            break;
        case Page::Radio:
            for (RadioButton& radio : radios_) {
                focus_.add(&radio);
            }
            break;
        case Page::Progress:
            for (RadioButton& radio : progress_states_) {
                focus_.add(&radio);
            }
            break;
        case Page::Slider:
            for (Slider& slider : sliders_) {
                focus_.add(&slider);
            }
            break;
        case Page::Icons:
            focus_.add(&icon_search_);
            break;
        default:
            break;
    }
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
    if (window_ != nullptr) {
        // Wayland 由合成器接管拖动：可拖动区域 = 标题栏去掉右侧三个窗口按钮的部分。
        const float drag_right = std::min(title_bar_.bar.right(), title_bar_.btn_minimize.x);
        window_->set_drag_area(title_bar_.bar.x, title_bar_.bar.y,
                               std::max(drag_right - title_bar_.bar.x, 0.0f),
                               title_bar_.bar.h);
    }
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

    // 页面区域 = 窗口去掉导航栏，再扣一圈内边距（两栏切分 + 内缩）。
    Rect main_area;
    {
        Rect nav_area;
        split_x(Rect{0.0f, 0.0f, width_, height_}, nav_w, 0.0f, nav_area, main_area);
        main_area.y = view_top;
        main_area.h = view_h;
        main_area = padding(main_area, kContentPadding * s);
    }
    page_x_ = main_area.x;
    page_y_ = main_area.y - scroll_offset;
    content_w_ = main_area.w;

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
        case Page::Number:
            content_bottom = layout_number(top, s);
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
        case Page::Check:
            content_bottom = layout_check(top, s);
            break;
        case Page::Radio:
            content_bottom = layout_radio(top, s);
            break;
        case Page::Slider:
            content_bottom = layout_slider(top, s);
            break;
        case Page::Progress:
            content_bottom = layout_progress(top, s);
            break;
        case Page::Canvas:
            content_bottom = layout_canvas(top, s);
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

float Gallery::layout_number(float top, float s) {
    const Theme& theme = themes_.theme();
    VStack stack;
    stack.reset(page_x_, top, content_w_, kSectionGap * s);
    float bottom = top;
    for (NumberBox& box : number_boxes_) {
        box.measure(s);
        box.place(page_x_, stack.next(box.height));
        bottom = box.field.bottom();
    }

    note_.text =
        "只接受数字：min_value / max_value 限制范围（失焦或步进后钳制），step 为步进量，"
        "mode 选整数或小数；输入中右侧出现清除 ×，上下箭头与 ↑ / ↓ 键按步长增减。"
        "清空后失焦会自动切回 base_value（基准值），reset() 恢复 default_value（默认值）。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, bottom + kSectionGap * s, content_w_);
    return note_.rect.bottom();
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

float Gallery::layout_check(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    // 第一行三种状态，第二行禁用示例。
    const int row_ends[2][2] = {{0, 3}, {3, 5}};
    for (const auto& row : row_ends) {
        float x = page_x_;
        float row_h = 0.0f;
        for (int i = row[0]; i < row[1]; ++i) {
            CheckBox& check = checks_[static_cast<size_t>(i)];
            check.measure(text_, theme, s);
            check.place(x, y, s);
            x += check.rect.w + kRadioGap * s;
            row_h = std::max(row_h, check.rect.h);
        }
        y += row_h + kRowGap * s;
    }

    note_.text =
        "方框 20 × 20、圆角 4：未选中是中性细边框（1），悬停 / 按下叠一层很浅的灰；"
        "勾选后填充强调色、边框淡出，对勾从中心略微放大淡入。打开 three_state 后点击循环"
        "「未选 → 勾选 → 不确定（横杠）」，on_change 回调会带上 CheckState。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_radio(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    // 第一行一组（互斥），第二行是禁用示例。
    const int row_ends[2][2] = {{0, 3}, {3, 5}};
    for (const auto& row : row_ends) {
        float x = page_x_;
        float row_h = 0.0f;
        for (int i = row[0]; i < row[1]; ++i) {
            RadioButton& radio = radios_[static_cast<size_t>(i)];
            radio.measure(text_, theme, s);
            radio.place(x, y, s);
            x += radio.rect.w + kRadioGap * s;
            row_h = std::max(row_h, radio.rect.h);
        }
        y += row_h + kRowGap * s;
    }

    note_.text =
        "圆环直径 20：选中为强调色粗环（环厚 4，中间透出背景），选中瞬间从中心放大；"
        "未选中为中性细环（1），悬停有一层很浅的灰底衬。悬停 / 按下时内孔按滑块圆点同一套"
        "半径补间（6 → 7 → 5），环厚随之变细 / 加粗。组内互斥由使用方维护："
        "在 on_select 里把其他项 set_checked(false)。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_slider(float top, float s) {
    const Theme& theme = themes_.theme();
    float y = top;
    const float label_w = kSliderLabelWidth * s;
    for (Slider& slider : sliders_) {
        slider.measure(text_, theme, s);
        slider.place(page_x_, y, label_w, s);
        y += slider.rect.h + kRowGap * s;
    }

    note_.text = "点击轨道直接跳转，拖动滑块连续调节；方向键 ±5%，Home / End 直达两端。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, y + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_progress(float top, float s) {
    const Theme& theme = themes_.theme();

    // 左右两栏：左边加载条占满，右边固定 220pt 放状态单选（窄屏时压到下面）。
    const bool stacked = stack_vertically(width_ / s);
    Rect left_column{page_x_, top, content_w_, 0.0f};
    Rect right_column{page_x_, top, content_w_, 0.0f};
    if (stacked) {
        Rect below;
        split_y(Rect{page_x_, top, content_w_, 240.0f * s}, 40.0f * s, kSectionGap * s, left_column,
                below);
        right_column = below;
    } else {
        split_x(Rect{page_x_, top, content_w_, 0.0f}, std::max(content_w_ - 220.0f * s -
                                                                 64.0f * s, 0.0f),
                64.0f * s, left_column, right_column);
    }

    // 左：单条加载条（无说明列、无百分比）。
    progress_bar_.measure(text_, theme, s);
    progress_bar_.place(left_column.x, left_column.y, 0.0f, s);

    // 右：状态单选（小标题 + 竖排三项）。
    progress_state_caption_.layout(text_, theme, s, right_column.x, right_column.y, 0.0f);
    float y = progress_state_caption_.rect.bottom() + kRowGap * s;
    for (RadioButton& radio : progress_states_) {
        radio.measure(text_, theme, s);
        radio.place(right_column.x, y, s);
        y += radio.rect.h;
    }

    note_.text =
        "背景为 2 高细线，高亮条 4 高、圆角收口；运行中为不确定态循环滑动（一段连贯滑过"
        "轨道，不会出现两段）。右侧单选切到暂停 / 错误会换成警示色（浅色 #9D5D00 / "
        "#C42B1C，深色 #FCE100 / #FF99A4），并先缩到最左端再展开到设定值 45%。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_,
                 std::max(progress_bar_.rect.bottom(), y) + kSectionGap * s, content_w_);
    return note_.rect.bottom();
}

float Gallery::layout_canvas(float top, float s) {
    const Theme& theme = themes_.theme();
    const float gap = kRowGap * s;
    float y = top;

    // 工具行：清空 / 撤销 / 橡皮 / 笔粗。
    canvas_clear_.measure(text_, theme, s);
    canvas_clear_.place(page_x_, y);
    canvas_undo_.measure(text_, theme, s);
    canvas_undo_.place(canvas_clear_.rect.right() + gap, y);

    const float eraser_label_w =
        text_width(text_, canvas_eraser_.label.c_str(), kFaceRegular, theme.body.size * s);
    canvas_eraser_.measure(eraser_label_w, theme, s);
    canvas_eraser_.place(canvas_undo_.rect.right() + gap * 2.0f, y, s);
    const float tools_h = std::max(canvas_clear_.rect.h, canvas_eraser_.rect.h);
    y += tools_h + gap;

    // 颜色：色块按钮，当前色外沿高亮。
    float color_x = page_x_;
    float colors_h = 0.0f;
    for (ColorButton& button : canvas_colors_) {
        button.measure(theme, s);
        button.place(color_x, y);
        color_x += button.rect.w + gap;
        colors_h = std::max(colors_h, button.rect.h);
    }
    y += colors_h + gap;

    canvas_width_.measure(text_, theme, s);
    canvas_width_.place(page_x_, y, kSliderLabelWidth * s, s);
    y += canvas_width_.rect.h + gap;

    // 工具状态同步给画布。
    canvas_.set_eraser(canvas_eraser_.is_on());
    canvas_.set_brush_width(1.0f + canvas_width_.value * 29.0f);
    canvas_.rect = Rect{page_x_, y, content_w_, kCanvasHeight * s};
    y = canvas_.rect.bottom() + kSectionGap * s;

    note_.text = "在画布内按住左键即可绘制，颜色用上方按钮切换；橡皮是真正的擦除，会露出画布底色。";
    note_.face = kFaceRegular;
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Secondary;
    note_.wrap = true;
    note_.layout(text_, theme, s, page_x_, y, content_w_);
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
    // 流式网格：列数按可用宽度自适应（每格至少 kIconMinCellWidth，窄屏时收紧到 160）。
    const float min_cell =
        (breakpoint_for(width_ / s) == Breakpoint::Compact ? 160.0f : kIconMinCellWidth) * s;
    const float view_top = icon_search_.field.bottom() + kRowGap * s;
    const float available = std::max(height_ - view_top - kContentPadding * s, 120.0f * s);
    FlowLayout flow;
    flow.reset(Rect{page_x_, view_top, content_w_, available}, min_cell, kIconCellHeight * s,
               kTileGap * s, kIconsRowGap * s);
    icons_view_.layout(page_x_, view_top, content_w_, available, flow.content_height(count), s);

    // 关键词变化后把滚动位置拉回顶部。
    if (icon_search_.text != icon_filter_source_) {
        icon_filter_source_ = icon_search_.text;
        icons_view_.bar.set_value(0.0);
    }

    const Rect content = icons_view_.content_rect();
    flow.reset(content, min_cell, kIconCellHeight * s, kTileGap * s, kIconsRowGap * s);
    const float cell_w = flow.cell_width();
    const float cell_h = kIconCellHeight * s;

    for (IconTile& tile : icon_tiles_) {
        tile.visible = false;
    }

    const float offset = icons_view_.offset();
    for (int i = 0; i < count; ++i) {
        IconTile& tile = icon_tiles_[static_cast<size_t>(icon_matches_[static_cast<size_t>(i)])];
        const Rect cell = flow.cell(i);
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
    note_.style = TextStyle::Caption;
    note_.role = TextRole::Tertiary;
    note_.wrap = false;

    // 检查更新：按钮 + 右侧结果（横向堆叠，垂直居中）。
    const float check_y = about_os_value_.rect.bottom() + kRowGap * s;
    update_check_.measure(text_, theme, s);
    HStack check_row;
    check_row.reset(Rect{page_x_, check_y, content_w_, update_check_.rect.h}, kRowGap * s,
                    AlignY::Center);
    const Rect check_button = check_row.next(update_check_.rect.w, update_check_.rect.h);
    const Rect check_text = check_row.next(0.0f, theme.caption.line_height * s);
    update_check_.place(check_button.x, check_y);
    update_result_.layout(text_, theme, s, check_text.x, check_y, 0.0f);
    update_result_.rect.y += (update_check_.rect.h - update_result_.rect.h) * 0.5f;

    // 更新日志：标题 + 每行版本号与说明。
    float y = std::max(update_check_.rect.bottom(), update_result_.rect.bottom()) +
              kSectionGap * s;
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
    // 后台线程只负责网络，替换标签 / 更新提示都在主线程做。
    Changelog remote;
    const ChangelogFeed::Status status = changelog_feed_.poll(remote);
    if (status == ChangelogFeed::Status::Ready) {
        changelog_ = remote;
        apply_changelog(changelog_.entries);
        if (checking_update_) {
            finish_update_check();
        }
    } else if (status == ChangelogFeed::Status::Failed && checking_update_) {
        checking_update_ = false;
        update_result_.text = "检查失败，请检查网络";
    }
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
        case Page::Number:
            for (const NumberBox& box : number_boxes_) {
                box.draw(ctx);
            }
            note_.draw(ctx);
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
        case Page::Check:
            for (const CheckBox& check : checks_) {
                check.draw(ctx);
            }
            note_.draw(ctx);
            break;
        case Page::Radio:
            for (const RadioButton& radio : radios_) {
                radio.draw(ctx);
            }
            note_.draw(ctx);
            break;
        case Page::Slider:
            for (const Slider& slider : sliders_) {
                slider.draw(ctx);
            }
            note_.draw(ctx);
            break;
        case Page::Progress:
            progress_bar_.draw(ctx);
            progress_state_caption_.draw(ctx);
            for (const RadioButton& radio : progress_states_) {
                radio.draw(ctx);
            }
            note_.draw(ctx);
            break;
        case Page::Canvas:
            canvas_clear_.draw(ctx);
            canvas_undo_.draw(ctx);
            canvas_eraser_.draw(ctx);
            for (const ColorButton& button : canvas_colors_) {
                button.draw(ctx);
            }
            canvas_width_.draw(ctx);
            canvas_.draw(ctx);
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
            update_check_.draw(ctx);
            update_result_.draw(ctx);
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

std::string Gallery::page_title() const {
    switch (page_) {
        case Page::Home:
            return "欢迎使用 AetherUI";
        case Page::TextBox:
            return "输入框";
        case Page::Number:
            return "数字框";
        case Page::Button:
            return "按钮";
        case Page::Dropdown:
            return "下拉框";
        case Page::Toggle:
            return "开关";
        case Page::Check:
            return "复选框";
        case Page::Radio:
            return "单选";
        case Page::Slider:
            return "滑块";
        case Page::Progress:
            return "加载条";
        case Page::Canvas:
            return "画板";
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
        case Page::Number:
            return "NumberBox · 圆角 6 · 只接受数字 · 范围钳制 · 步进按钮与 ↑↓ 键 · 输入中显示清除 "
                   "× · 整数 / 小数模式";
        case Page::Button:
            return "Button · Primary / Standard · 图标 / 文字 / 禁用 · 四态（Normal / "
                   "PointerOver / Pressed / Disabled）· 自动内容尺寸 + 最小高度兜底";
        case Page::Dropdown:
            return "Dropdown × 7 · 4 个菜单项组合 + 3 种面板位置（上方 / 居中 / 下方）";
        case Page::Toggle:
            return "ToggleSwitch · 点击切换 · 按住滑块拖拽实时跟随，松开后按轨道中点吸附 · 拖拽放大 "
                   "/ 回弹 · 禁用态不可交互";
        case Page::Check:
            return "CheckBox · 方框 20 / 圆角 4 · 勾选填充强调色 + 对勾淡入 · 三态可开 · "
                   "悬停 / 按下很浅的灰底 · 点击或 Space 切换";
        case Page::Radio:
            return "RadioButton · 圆环直径 20 · 选中为强调色粗环（4）/ 未选中细环（1）· "
                   "悬停 / 按下内孔补间同滑块圆点（6 → 7 → 5）· 点击或 Space 选择 · "
                   "组内互斥由调用方维护";
        case Page::Slider:
            return "Slider · 轨道 4 / 圆角 2 · 手柄直径 20（内点 12 → 悬停 14 → 按下 10）· "
                   "点击跳转 / 拖拽逐格步进 / 方向键 / Home / End";
        case Page::Progress:
            return "ProgressBar · 背景细线 2 / 高亮条 4 · 右侧单选切换状态（运行中 / 暂停 / 错误）"
                   "· 切换带收拢 → 拉伸动画";
        case Page::Fonts:
            return "Fonts · 库内嵌字体直接调用，示例文本按对应字体族与字重渲染";
        case Page::Canvas:
            return "Canvas · 只提供画布与绘制 / 颜色 / 粗细 / 橡皮接口 · 工具全部由按钮、开关、滑块"
                   "拼装 · 当前 " +
                   std::to_string(canvas_.stroke_count()) + " 笔";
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
            case Page::Number:
                forward_events(number_boxes_, event, ui);
                break;
            case Page::Button:
                forward_events(buttons_, event, ui);
                break;
            case Page::Toggle:
                forward_events(toggles_, event, ui);
                break;
            case Page::Check:
                forward_events(checks_, event, ui);
                break;
            case Page::Radio:
                forward_events(radios_, event, ui);
                break;
            case Page::Progress:
                forward_events(progress_states_, event, ui);
                break;
            case Page::Slider:
                forward_events(sliders_, event, ui);
                break;
            case Page::Canvas:
                canvas_.handle_event(event, ui);
                canvas_clear_.handle_event(event, ui);
                canvas_undo_.handle_event(event, ui);
                canvas_eraser_.handle_event(event, ui);
                canvas_width_.handle_event(event, ui);
                forward_events(canvas_colors_, event, ui);
                break;
            case Page::Icons:
                icon_search_.handle_event(event, ui);
                forward_events(icon_tiles_, event, ui);
                icons_view_.handle_event(event, ui);
                break;
            case Page::About:
                update_check_.handle_event(event, ui);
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