//! Gallery：控件库的演示窗口。
//!
//! 左侧 NavigationView + 自绘 TitleBar + 右上角主题下拉框；
//! 页面：主页 / 输入框 / 数字框 / 按钮 / 下拉框 / 开关 / 单选 / 滑块 / 加载条 / 画板 / 字体 / 图标 / 关于。
//! 本文件只做「组合 + 调用控件」：命中测试、事件分发、焦点、滚动、主题
//! 全部由 ui 层的控件自己完成。

#pragma once

#include <string>
#include <vector>

#include "app/changelog.h"
#include "gfx/surface.h"
#include "platform/window.h"
#include "text/font.h"
#include "ui/button.h"
#include "ui/canvas.h"
#include "ui/card.h"
#include "ui/check_box.h"
#include "ui/color_button.h"
#include "ui/dropdown.h"
#include "ui/focus.h"
#include "ui/icon_tile.h"
#include "ui/label.h"
#include "ui/navigation.h"
#include "ui/number_box.h"
#include "ui/progress_bar.h"
#include "ui/radio_button.h"
#include "ui/scroll_view.h"
#include "ui/slider.h"
#include "ui/text_box.h"
#include "ui/theme_manager.h"
#include "ui/title_bar.h"
#include "ui/toggle_switch.h"

namespace aether {

enum class Page {
    Home,
    TextBox,
    Number,
    Button,
    Dropdown,
    Toggle,
    Check,
    Radio,
    Slider,
    Progress,
    Canvas,
    Fonts,
    Icons,
    About
};

class Gallery {
public:
    /// `title` 与 `icon` 由 App 统一给出（与窗口标题 / 任务栏图标同源）。
    Gallery(TextRenderer& text, const std::string& title, const AppIcon& icon);

    void set_viewport(float width, float height, float scale);
    /// 绑定窗口：布局时把标题栏的可拖动区域告诉窗口（Wayland 由合成器拖动窗口）。
    void attach(Window& window) { window_ = &window; }
    void set_page(Page page, double now);
    Page page() const { return page_; }

    void handle_event(const Event& event, Window& window, double now);
    void draw(Surface& surface, double now);

    bool dark() const { return themes_.dark(); }
    /// 窗口外沿 1px 边框的颜色（跟随主题，具体绘制由窗口控件负责）。
    Color window_border_color() const { return themes_.theme().window_stroke; }
    void toggle_theme(double now);
    /// 直接指定明暗（截图模式 / 系统主题变化）。
    void set_theme_mode(bool dark);

    /// 截图模式：强制展开某个下拉面板（"theme" / "d0".."d3" / "p0".."p2"）。
    void debug_open(const std::string& which, double now);

private:
    /// 把控件的宿主请求转给窗口。
    class Host : public WidgetHost {
    public:
        void bind(Window* window) { window_ = window; }

        void request_close() override {
            if (window_ != nullptr) {
                window_->request_close();
            }
        }
        void minimize() override {
            if (window_ != nullptr) {
                window_->minimize();
            }
        }
        void toggle_maximize() override {
            if (window_ != nullptr) {
                window_->toggle_maximize();
            }
        }
        bool maximized() const override { return window_ != nullptr && window_->maximized(); }
        void begin_drag() override {
            if (window_ != nullptr) {
                window_->begin_drag();
            }
        }
        void set_text_input_area(float x, float y, float w, float h) override {
            if (window_ != nullptr) {
                window_->set_text_input_area(x, y, w, h);
            }
        }
        void clear_text_input_area() override {
            if (window_ != nullptr) {
                window_->clear_text_input_area();
            }
        }
        bool system_dark() const override { return window_ == nullptr || window_->system_dark(); }

    private:
        Window* window_ = nullptr;
    };

    void build_widgets();
    /// 用给定条目重建关于页的更新日志标签（内置条目 / 远端拉取到的条目都走这里）。
    void apply_changelog(const std::vector<ChangelogEntry>& entries);
    /// 「检查更新」有结果后写提示：比远端 latest 与当前版本。
    void finish_update_check();
    /// 按当前页面重建可聚焦控件列表（其他页面的控件布局是旧的，不能参与命中）。
    void refresh_focus_targets();

    // ---- 布局 ----
    void layout(double now);
    /// 各页面布局：返回内容底边（屏幕像素），用于给内容区滚动条算内容高度。
    float layout_home(float top, float s);
    float layout_text_box(float top, float s);
    float layout_number(float top, float s);
    float layout_button(float top, float s);
    float layout_dropdown(float top, float s);
    float layout_toggle(float top, float s);
    float layout_check(float top, float s);
    float layout_radio(float top, float s);
    float layout_slider(float top, float s);
    float layout_progress(float top, float s);
    float layout_canvas(float top, float s);
    float layout_fonts(float top, float s);
    float layout_icons(float top, float s);
    float layout_about(float top, float s);
    /// 按搜索框内容重建 `icon_matches_`。
    void update_icon_filter();

    // ---- 绘制 ----
    void draw_page(const Context& ctx);
    void draw_icons(const Context& ctx);

    std::string page_title() const;
    std::string page_caption() const;
    /// 关闭所有展开的面板（切页时用）。
    void close_panels(double now);

    TextRenderer& text_;
    ThemeManager themes_;
    Host host_;
    /// 只用于把标题栏拖动区域同步给窗口，不参与事件分发。
    Window* window_ = nullptr;
    FocusManager focus_;
    DropdownGroup dropdowns_group_;

    float width_ = 1120.0f;
    float height_ = 720.0f;
    float scale_ = 1.0f;

    Page page_ = Page::Home;
    NavigationView nav_;
    TitleBar title_bar_;
    Dropdown theme_dropdown_;

    std::vector<TextBox> boxes_;
    /// 数字框演示：整数 / 小数 / 大步长 / 禁用。
    std::vector<NumberBox> number_boxes_;
    std::vector<Dropdown> dropdowns_;
    std::vector<Dropdown> placement_dropdowns_;
    std::vector<Button> buttons_;
    std::vector<IconTile> icon_tiles_;
    ToggleSwitch toggles_[2];
    /// 复选框演示：未选 / 已选 / 不确定 / 两个禁用。
    std::vector<CheckBox> checks_;
    /// 单选框演示：一组三个 + 两个禁用示例。
    std::vector<RadioButton> radios_;

    /// 滑块演示：默认 / 显示数值 / 步进 10% / 禁用。
    std::vector<Slider> sliders_;

    /// 加载条演示：单条 + 右侧状态单选（运行中 / 暂停 / 错误）。
    ProgressBar progress_bar_;
    std::vector<RadioButton> progress_states_;
    Label progress_state_caption_;

    /// 画板演示：画布 + 清空 / 撤销 / 橡皮 / 笔粗 + 颜色按钮。
    Canvas canvas_;
    Button canvas_clear_;
    Button canvas_undo_;
    ToggleSwitch canvas_eraser_;
    Slider canvas_width_;
    std::vector<Color> canvas_palette_;
    std::vector<ColorButton> canvas_colors_;
    int canvas_color_index_ = 0;

    /// 图标页搜索框（右侧为内嵌放大镜），按名称过滤图标卡片。
    TextBox icon_search_;
    /// 当前命中的图标下标（每帧按关键词重建）。
    std::vector<int> icon_matches_;
    /// 上一次过滤用的关键词（变化时把滚动位置拉回顶部）。
    std::string icon_filter_source_;

    ScrollView icons_view_;
    /// 内容区滚动：除图标页（自己有视口）外的所有页面共用。
    ScrollView page_scroll_;
    /// 上一帧的内容高度，用来夹紧本帧滚动位置（避免重复排版）。
    float page_content_h_ = 0.0f;
    std::vector<Card> font_cards_;
    std::vector<Label> font_meta_;
    std::vector<Label> font_sample_;
    /// 字体页下方的「标签控件」演示（字号 / 字重 / 斜体 / 颜色）。
    std::vector<Label> label_demo_;
    Label label_demo_caption_;

    PageHeader header_;
    Label paragraph_;
    Label note_;
    Label footer_;
    /// 关于页的系统版本行：说明 + 取值。
    Label about_os_caption_;
    Label about_os_value_;
    /// 关于页「更新日志」：标题 + 每行（版本号 / 日期 + 说明）。
    Label changelog_caption_;
    std::vector<Label> changelog_version_;
    std::vector<Label> changelog_summary_;
    /// 启动时在后台拉取远端 changelog.json，到了就替换上面的标签。
    ChangelogFeed changelog_feed_;
    /// 关于页「检查更新」：按钮 + 右侧结果文字，以及当前的日志数据（内置或远端）。
    Button update_check_;
    Label update_result_;
    Changelog changelog_;
    bool checking_update_ = false;

    int button_clicks_ = 0;
    int copied_icon_ = -1;
    std::string dropdown_notice_;

    /// 页面坐标：内容区左上角。
    float page_x_ = 0.0f;
    float page_y_ = 0.0f;
    float content_w_ = 0.0f;
    /// 当前帧时刻（控件回调里切页要用）。
    double now_ = 0.0;

    // 图标下标（构造时解析一次）。
    int icon_home_ = -1;
    int icon_cursor_ = -1;
    int icon_number_ = -1;
    int icon_control_button_ = -1;
    int icon_chevron_down_ = -1;
    int icon_toggle_ = -1;
    int icon_check_ = -1;
    int icon_radio_ = -1;
    int icon_slider_ = -1;
    int icon_progress_ = -1;
    int icon_canvas_ = -1;
    int icon_text_font_ = -1;
    int icon_grid_ = -1;
    int icon_info_ = -1;
    int icon_copy_ = -1;
    int icon_dismiss_ = -1;
};

}  // namespace aether
