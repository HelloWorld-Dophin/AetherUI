//! Wayland 的平台特化层：上屏、命中测试（窗口拖动/边缘缩放）。
//!
//! SDL 3.2 的 Wayland 后端没有窗口 framebuffer，`SDL_GetWindowSurface` 会退化成
//! renderer + EGL（Mesa 的 dmabuf）；treeland 导入这类 buffer 失败会直接断开连接。
//! 所以像素自己用 wl_shm 提交，完全不碰 GPU；拖动则利用 SDL 的命中测试把区域
//! 交给合成器做 xdg_toplevel_move / resize。Window 只按 active() 走分支。

#pragma once

#include <cstddef>
#include <cstdint>

#include "gfx/geometry.h"
#include "gfx/surface.h"

struct SDL_Window;
struct wl_display;
struct wl_surface;
struct wl_shm;
struct wl_buffer;
struct wl_registry;

namespace aether {

/// 在 SDL_Init 之前补齐 Wayland 连接所需的变量。
///
/// SSH 登录的 shell 没有图形会话环境：`WAYLAND_DISPLAY` 为空、`XDG_RUNTIME_DIR`
/// 往往也没设。这里从运行目录里挑一个 wayland socket 顶上，省得手动 export。
/// 非 Wayland 构建下是空函数。
void prepare_wayland_environment();

class WaylandSurface {
public:
    WaylandSurface();
    ~WaylandSurface();

    WaylandSurface(const WaylandSurface&) = delete;
    WaylandSurface& operator=(const WaylandSurface&) = delete;

    /// 绑定 SDL 窗口：不是 Wayland 后端时返回 false，且不留下任何状态。
    /// 成功后会接管上屏（wl_shm）并注册拖动/缩放的命中测试。
    bool attach(SDL_Window* window);
    void destroy();
    /// 只有真正绑定了 wl_shm 才算启用，绑定失败时 Window 会退回 SDL 的表面路径。
    bool active() const { return surface_ != nullptr; }

    /// 可拖动区域（物理像素，一般是标题栏去掉右侧窗口按钮的部分）。
    void set_drag_area(const Rect& area) { drag_area_ = area; }
    void set_scale(float scale) { scale_ = scale > 0.0f ? scale : 1.0f; }

    /// 命中测试（窗口逻辑坐标）。返回值是 SDL_HITTEST_* 的枚举序号：
    /// 0 普通、1 可拖动、2..9 八向缩放，顺序与 SDL_HitTestResult 一致。
    /// 公开只是为了给 SDL 的回调转发用，界面层不要直接调。
    int hit_test_region(int x, int y) const;

    /// 取本帧可写的像素缓冲（尺寸变化时重建 wl_buffer）。
    Surface begin(int width, int height);
    /// end_frame 里画完边框后取回同一块缓冲。
    Surface frame() const;
    /// 把本帧提交给合成器。
    void commit();

private:
    struct Slot {
        struct wl_buffer* buffer = nullptr;
        uint32_t* pixels = nullptr;
        void* map = nullptr;
        size_t size = 0;
        int width = 0;
        int height = 0;
        bool busy = false;
    };

    bool bind_shm();
    bool ensure_slot(Slot& slot, int width, int height);
    void release_slot(Slot& slot);

    static void on_registry_global(void* data, struct wl_registry* registry, uint32_t name,
                                   const char* interface, uint32_t version);
    static void on_registry_remove(void* data, struct wl_registry* registry, uint32_t name);
    static void on_buffer_release(void* data, struct wl_buffer* buffer);

    struct wl_display* display_ = nullptr;
    struct wl_surface* surface_ = nullptr;
    struct wl_shm* shm_ = nullptr;
    struct wl_registry* registry_ = nullptr;
    /// 命中测试要问窗口当前逻辑尺寸（拉伸过程中 buffer 尺寸可能滞后一帧）。
    SDL_Window* window_ = nullptr;
    /// 双缓冲：合成器还没 release 的槽不能改写，否则画面会撕裂。
    Slot slots_[2];
    Slot* current_ = nullptr;
    /// 可拖动区域（物理像素），每次排版由界面层刷新。
    Rect drag_area_{};
    float scale_ = 1.0f;
};

}  // namespace aether
