//! Wayland 原生上屏：把 CPU 光栅结果装进 wl_shm buffer 直接提交给合成器。
//!
//! SDL 3.2 的 Wayland 后端没有窗口 framebuffer，`SDL_GetWindowSurface` 会退化成
//! renderer + EGL（Mesa 的 dmabuf）；treeland 导入这类 buffer 失败会直接断开连接。
//! 这里只借 SDL 建窗口、处理输入，像素自己用 wl_shm 提交，完全不碰 GPU。

#pragma once

#include <cstddef>
#include <cstdint>

#include "gfx/surface.h"

struct wl_display;
struct wl_surface;
struct wl_shm;
struct wl_buffer;
struct wl_registry;

namespace aether {

class WaylandSurface {
public:
    WaylandSurface();
    ~WaylandSurface();

    WaylandSurface(const WaylandSurface&) = delete;
    WaylandSurface& operator=(const WaylandSurface&) = delete;

    /// 绑定 SDL 给出的 wl_display / wl_surface（xdg_toplevel 角色已由 SDL 建好）。
    bool attach(void* display, void* surface);
    void destroy();
    bool valid() const { return surface_ != nullptr; }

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
    /// 双缓冲：合成器还没 release 的槽不能改写，否则画面会撕裂。
    Slot slots_[2];
    Slot* current_ = nullptr;
};

}  // namespace aether
