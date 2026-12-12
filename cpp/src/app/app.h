//! App：窗口 + 主循环 + 帧节流。
//!
//! 界面只需要提供三个回调：事件、推进、绘制。窗口拥有权、事件轮询、
//! 动画时钟与每帧限速都在这里，演示程序不再自己写 `while` 循环。
//! 窗口的标题与图标只在这里传一次，标题栏与任务栏图标都从同一来源取。

#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "platform/window.h"
#include "ui/app_icon.h"

namespace aether {

class App {
public:
    /// 创建窗口：`title` 为窗口标题；`icon` 为内置 Fluent 图标名（如 `"SPARKLE"`）
    /// 或 SVG 文件（绝对路径，或 `assets/icons/` 下的相对名如 `"sparkle.svg"`）。
    bool create(const char* title, const char* icon, int width, int height);

    /// 改标题（任务栏 / Alt-Tab 显示）。
    void set_title(const char* title);
    /// 改图标：内置图标名或 SVG 路径，同时更新任务栏 / Alt-Tab 图标，
    /// 标题栏 logo 从 `icon()` 取新值。返回是否成功解析出图标。
    bool set_icon(const char* icon);
    /// 改窗口内容尺寸（逻辑点）。
    void set_size(int width, int height);
    /// 是否允许用户拖边缘拉伸（默认允许）。
    void set_resizable(bool value);
    /// 最小内容尺寸（逻辑点）。
    void set_min_size(int width, int height);

    Window& window() { return window_; }
    /// 标题与图标统一存在 ui 层的 `AppIdentity` 里（标题栏、任务栏共用同一份）。
    const std::string& title() const;
    const AppIcon& icon() const;

    /// 解析图标来源：先在 `assets/` 与 `assets/icons/` 下找同名文件（SVG），
    /// 找不到再把整串当内置图标名。离屏截图等不开窗口的入口也走这里。
    static AppIcon resolve_icon(const char* icon);

    /// 帧间隔（秒）；0 表示不限帧。
    void set_frame_interval(double seconds);

    /// 一条输入事件（`Event::Type::Quit` 由 App 自己处理）。
    std::function<void(const Event&, Window&, double)> on_event;
    /// 每帧推进（可选），在绘制之前调用。
    std::function<void(double)> on_tick;
    /// 绘制一帧。
    std::function<void(Surface&, Window&, double)> on_draw;
    /// 绘制之后问界面「还需要下一帧吗」（动画未结束、光标在闪、后台任务待应用）。
    /// 不设置时按「没有动画」处理：事件驱动的重绘照常，空闲时停下来等事件。
    std::function<bool(double)> needs_frame;

    /// 阻塞运行事件循环，直到 `quit()` / 关闭窗口，返回退出码（对标 `QCoreApplication::exec`）。
    int exec();
    /// 立刻处理一轮事件队列后返回，不进入阻塞（对标 `processEvents`）。
    void process_events();
    /// 请求结束事件循环并指定退出码，可从任意线程调用（对标 `QCoreApplication::quit`）。
    void quit(int code = 0);
    /// 从任意线程投递一个任务到 UI 线程执行，并打断空闲等待（对标 `postEvent`）。
    void post(std::function<void()> task);
    /// `quit()` 传入的退出码。
    int exit_code() const { return exit_code_; }

private:
    /// 把 `AppIdentity::icon()` 栅格化成任务栏 / 窗口图标并交给窗口。
    void apply_icon();
    /// 有动画登记 / 界面要求 / 投递任务时返回 true（`fallback` 是没设置 `needs_frame` 时的答案）。
    bool wants_frame(double now, bool fallback) const;
    /// 执行所有已投递任务；返回是否有任务被执行。
    bool drain_posted();

    Window window_;
    double frame_interval_ = 1.0 / 60.0;
    double clock_ = 0.0;
    std::atomic<bool> quit_requested_{false};
    int exit_code_ = 0;
    mutable std::mutex posted_mutex_;
    std::vector<std::function<void()>> posted_;
    std::atomic<bool> posted_pending_{false};
};

}  // namespace aether
