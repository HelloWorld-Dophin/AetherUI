#include "app/app.h"

#include <algorithm>
#include <vector>

#include <SDL3/SDL.h>

#include "ui/app_identity.h"
#include "ui/theme.h"
#include "ui/widget.h"

namespace aether {
namespace {

/// 原生窗口图标边长（任务栏会自动缩放）。
constexpr int kWindowIconSize = 64;

double now_seconds() {
    static const double freq = static_cast<double>(SDL_GetPerformanceFrequency());
    return static_cast<double>(SDL_GetPerformanceCounter()) / freq;
}

}  // namespace

AppIcon App::resolve_icon(const char* icon) {
    const std::string source = icon != nullptr ? icon : "";
    std::string resolved = find_asset(source);
    if (resolved.empty()) {
        resolved = find_asset("icons/" + source);
    }
    return AppIcon(resolved.empty() ? source : resolved);
}

void App::apply_icon() {
    if (window_.native() == nullptr) {
        return;
    }
    // 任务栏 / Alt-Tab 图标：与标题栏 logo 同源，颜色取主题强调色。
    const Theme theme = window_.system_dark() ? Theme::dark_theme() : Theme::light();
    std::vector<uint32_t> argb;
    if (AppIdentity::icon().rasterize(kWindowIconSize, theme.accent_fill_default, argb)) {
        window_.set_icon(argb.data(), kWindowIconSize, kWindowIconSize);
    }
}

const std::string& App::title() const { return AppIdentity::title(); }

const AppIcon& App::icon() const { return AppIdentity::icon(); }

bool App::create(const char* title, const char* icon, int width, int height) {
    AppIdentity::set_title(title);
    if (!window_.create(AppIdentity::title().c_str(), width, height)) {
        return false;
    }
    AppIdentity::set_icon(icon);
    apply_icon();
    // 图标就绪后才上屏：X11（DDE）否则会先建任务栏条目、再因 _NET_WM_ICON 变化重建一次。
    window_.show();
    return true;
}

void App::set_title(const char* title) {
    AppIdentity::set_title(title);
    window_.set_title(AppIdentity::title().c_str());
    frame::request();  // 标题栏是自绘的，需要重画一帧才看得到
}

bool App::set_icon(const char* icon) {
    if (!AppIdentity::set_icon(icon)) {
        return false;
    }
    apply_icon();
    frame::request();  // 标题栏 logo 也跟着换，需要重画一帧
    return true;
}

void App::set_size(int width, int height) { window_.set_size(width, height); }

void App::set_resizable(bool value) { window_.set_resizable(value); }

void App::set_min_size(int width, int height) { window_.set_min_size(width, height); }

void App::set_frame_interval(double seconds) { frame_interval_ = std::max(seconds, 0.0); }

bool App::wants_frame(double now, bool fallback) const {
    // 控件在绘制时登记的动画请求（Anim 没走完、光标在闪、加载条在滑）由库自己取走。
    if (frame::take()) {
        return true;
    }
    return needs_frame ? needs_frame(now) : fallback;
}

void App::quit(int code) {
    exit_code_ = code;
    quit_requested_ = true;
}

void App::post(std::function<void()> task) {
    if (!task) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(posted_mutex_);
        posted_.push_back(std::move(task));
    }
    posted_pending_ = true;
    window_.wake();  // 打断空闲阻塞，让任务尽快跑
}

bool App::drain_posted() {
    if (!posted_pending_.exchange(false)) {
        return false;
    }
    std::vector<std::function<void()>> tasks;
    {
        std::lock_guard<std::mutex> lock(posted_mutex_);
        tasks.swap(posted_);
    }
    for (auto& task : tasks) {
        task();
    }
    return true;
}

void App::process_events() {
    drain_posted();
    Event event;
    while (window_.poll(event)) {
        if (event.type == Event::Type::Quit) {
            quit_requested_ = true;
            return;
        }
        if (on_event) {
            on_event(event, window_, clock_);
        }
    }
}

int App::exec() {
    double last_frame = now_seconds();
    /// 没有动画时多久回来看一次（系统主题变化、后台线程结果都靠它兜底）。
    constexpr int kIdleWaitMs = 100;

    // 首帧必画；之后由「动画登记 / needs_frame / 投递任务」决定要不要继续。
    bool redraw = true;
    while (!quit_requested_) {
        const double frame_begin = now_seconds();
        // 拖动窗口 / 断点暂停后时间差可能是几秒，卡住上限避免动画瞬移。
        const double dt = std::clamp(frame_begin - last_frame, 0.0, 0.1);
        last_frame = frame_begin;
        clock_ += dt;

        // 其他线程投递的任务先跑（等价于 Qt 的 posted events）。
        bool activity = drain_posted();

        Event event;
        while (window_.poll(event)) {
            activity = true;
            if (event.type == Event::Type::Quit) {
                quit_requested_ = true;
                break;
            }
            if (on_event) {
                on_event(event, window_, clock_);
            }
        }
        if (quit_requested_) {
            break;
        }

        if (on_tick) {
            on_tick(clock_);
        }

        // 空闲（没有输入事件、没有投递、界面也不要动画）：阻塞等事件，不再整帧重绘。
        if (!redraw && !activity) {
            window_.wait_event(kIdleWaitMs);
            redraw = wants_frame(clock_, false);
            continue;
        }

        Surface surface = window_.begin_frame();
        if (!surface.valid()) {
            // 最小化等情况下没有可写的表面，让出 CPU 等下一帧。
            SDL_Delay(4);
            redraw = false;
            continue;
        }
        // 绘制与上屏完全在 Window 内部完成：软件表面上它会自己比对上一帧，
        // 只把变化的矩形贴出去，调用方仍是「拿表面 → 画 → end_frame」。
        if (on_draw) {
            on_draw(surface, window_, clock_);
        }
        window_.end_frame();

        redraw = wants_frame(clock_, false);
        if (frame_interval_ > 0.0) {
            const double spent = now_seconds() - frame_begin;
            if (spent < frame_interval_) {
                SDL_Delay(static_cast<uint32_t>((frame_interval_ - spent) * 1000.0));
            }
        }
    }
    return exit_code_;
}

}  // namespace aether
