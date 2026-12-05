#include "platform/wayland_surface.h"

#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
// 用 memfd 建 shm 池：fd 关掉也不影响已经映射的页，合成器取的是同一块内存。
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <SDL3/SDL.h>
#include <wayland-client.h>
#endif

namespace aether {

#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
namespace {

constexpr uint32_t kBytesPerPixel = 4;

/// SDL 的命中测试回调（Wayland）：只做类型转换，判定在 hit_test_region。
SDL_HitTestResult SDLCALL hit_test_thunk(SDL_Window*, const SDL_Point* area, void* data) {
    if (area == nullptr || data == nullptr) {
        return SDL_HITTEST_NORMAL;
    }
    const auto* self = static_cast<const WaylandSurface*>(data);
    return static_cast<SDL_HitTestResult>(self->hit_test_region(area->x, area->y));
}

}  // namespace
#endif

#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
/// SDL 3.2 起 `SDL_getenv` 读的是 SDL 自己的环境副本，libwayland 仍读进程环境，
/// 所以两边都要写，否则会出现「程序里 setenv 了、SDL 却说 wayland 不可用」。
void set_env_both(const char* name, const char* value) {
    setenv(name, value, 1);
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value, true);
}
#endif

void prepare_wayland_environment() {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    // 正常桌面会话已经有连接信息，直接沿用。
    const char* display = SDL_getenv("WAYLAND_DISPLAY");
    if (display != nullptr && display[0] != '\0') {
        return;
    }
    std::string runtime;
    if (const char* dir = SDL_getenv("XDG_RUNTIME_DIR"); dir != nullptr && dir[0] != '\0') {
        runtime = dir;
    } else {
        runtime = "/run/user/" + std::to_string(static_cast<unsigned>(getuid()));
        set_env_both("XDG_RUNTIME_DIR", runtime.c_str());
    }
    DIR* handle = opendir(runtime.c_str());
    if (handle == nullptr) {
        return;
    }
    // 标准命名（wayland-0）优先，其次是 treeland.socket 这类合成器自定的名字。
    std::string fallback;
    while (const dirent* entry = readdir(handle)) {
        const std::string name = entry->d_name;
        if (name.size() <= 7 || name.compare(name.size() - 7, 7, ".socket") != 0) {
            continue;
        }
        struct stat info {};
        const std::string path = runtime + "/" + name;
        if (stat(path.c_str(), &info) != 0 || !S_ISSOCK(info.st_mode)) {
            continue;
        }
        if (name.rfind("wayland-", 0) == 0) {
            set_env_both("WAYLAND_DISPLAY", name.c_str());
            closedir(handle);
            return;
        }
        if (fallback.empty()) {
            fallback = name;
        }
    }
    closedir(handle);
    if (!fallback.empty()) {
        set_env_both("WAYLAND_DISPLAY", fallback.c_str());
        if (const char* log = SDL_getenv("AETHERUI_LOG");
            log != nullptr && log[0] != '\0' && log[0] != '0') {
            std::fprintf(stderr, "[aetherui] wayland socket 探测：%s/%s\n", runtime.c_str(),
                         fallback.c_str());
        }
    }
#endif
}

WaylandSurface::WaylandSurface() = default;

WaylandSurface::~WaylandSurface() { destroy(); }

bool WaylandSurface::attach(SDL_Window* window) {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    destroy();
    if (window == nullptr) {
        return false;
    }
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver == nullptr || std::strcmp(driver, "wayland") != 0) {
        return false;
    }
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    display_ = static_cast<struct wl_display*>(
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
    surface_ = static_cast<struct wl_surface*>(
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
    if (display_ == nullptr || surface_ == nullptr || !bind_shm()) {
        destroy();
        return false;
    }
    window_ = window;
    // 像素缓冲按物理像素提交，缩放交给合成器按 1:1 处理。
    wl_surface_set_buffer_scale(surface_, 1);
    // Wayland 没有「客户端自己挪窗口」：命中标题栏 / 边缘后由合成器 move / resize，
    // 命中时 SDL 会吞掉那次按下，所以区域必须由界面层给准（排除窗口按钮）。
    SDL_SetWindowHitTest(window, hit_test_thunk, this);
    return true;
#else
    (void)window;
    return false;
#endif
}

int WaylandSurface::hit_test_region(int x, int y) const {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    if (surface_ == nullptr) {
        return 0;
    }
    int logical_w = 0;
    int logical_h = 0;
    SDL_GetWindowSize(window_, &logical_w, &logical_h);
    const float lx = static_cast<float>(x);
    const float ly = static_cast<float>(y);
    // 8px 边缘拉伸区（与 Window 的 kResizeBorder 保持一致）。
    constexpr float kEdge = 6.0f;
    if (logical_w > 0 && logical_h > 0) {
        const bool left = lx < kEdge;
        const bool right = lx > static_cast<float>(logical_w) - kEdge;
        const bool top = ly < kEdge;
        const bool bottom = ly > static_cast<float>(logical_h) - kEdge;
        if (top && left) {
            return 2;  // SDL_HITTEST_RESIZE_TOPLEFT
        }
        if (top && right) {
            return 4;  // SDL_HITTEST_RESIZE_TOPRIGHT
        }
        if (bottom && left) {
            return 8;  // SDL_HITTEST_RESIZE_BOTTOMLEFT
        }
        if (bottom && right) {
            return 6;  // SDL_HITTEST_RESIZE_BOTTOMRIGHT
        }
        if (top) {
            return 3;  // SDL_HITTEST_RESIZE_TOP
        }
        if (bottom) {
            return 7;  // SDL_HITTEST_RESIZE_BOTTOM
        }
        if (left) {
            return 9;  // SDL_HITTEST_RESIZE_LEFT
        }
        if (right) {
            return 5;  // SDL_HITTEST_RESIZE_RIGHT
        }
    }
    // 界面层给的是物理像素，SDL 给的是逻辑点。
    const Rect drag{drag_area_.x / scale_, drag_area_.y / scale_, drag_area_.w / scale_,
                    drag_area_.h / scale_};
    return drag.contains(lx, ly) ? 1 : 0;  // SDL_HITTEST_DRAGGABLE
#else
    (void)x;
    (void)y;
    return 0;
#endif
}

void WaylandSurface::destroy() {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    for (Slot& slot : slots_) {
        release_slot(slot);
    }
    current_ = nullptr;
    if (registry_ != nullptr) {
        wl_registry_destroy(registry_);
        registry_ = nullptr;
    }
    shm_ = nullptr;
    window_ = nullptr;
    // display / surface 归 SDL 所有，这里只丢引用。
    surface_ = nullptr;
    display_ = nullptr;
#endif
}

#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
bool WaylandSurface::bind_shm() {
    registry_ = wl_display_get_registry(display_);
    if (registry_ == nullptr) {
        return false;
    }
    static const struct wl_registry_listener listener = {on_registry_global, on_registry_remove};
    wl_registry_add_listener(registry_, &listener, this);
    // 一次 roundtrip 就能拿到 wl_shm；SDL 的事件循环是单线程的，此刻不会有别的读取方。
    wl_display_roundtrip(display_);
    return shm_ != nullptr;
}

void WaylandSurface::on_registry_global(void* data, struct wl_registry* registry, uint32_t name,
                                        const char* interface, uint32_t version) {
    (void)version;
    auto* self = static_cast<WaylandSurface*>(data);
    if (self->shm_ == nullptr && std::strcmp(interface, wl_shm_interface.name) == 0) {
        self->shm_ = static_cast<struct wl_shm*>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    }
}

void WaylandSurface::on_registry_remove(void* data, struct wl_registry* registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

void WaylandSurface::on_buffer_release(void* data, struct wl_buffer* buffer) {
    (void)buffer;
    static_cast<Slot*>(data)->busy = false;
}

bool WaylandSurface::ensure_slot(Slot& slot, int width, int height) {
    if (slot.buffer != nullptr && slot.width == width && slot.height == height) {
        return true;
    }
    release_slot(slot);
    if (shm_ == nullptr || width <= 0 || height <= 0) {
        return false;
    }
    const int stride = width * static_cast<int>(kBytesPerPixel);
    const size_t size = static_cast<size_t>(stride) * static_cast<size_t>(height);
    const int fd = memfd_create("aetherui-shm", MFD_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    if (ftruncate(fd, static_cast<off_t>(size)) != 0) {
        close(fd);
        return false;
    }
    void* map = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return false;
    }
    struct wl_shm_pool* pool = wl_shm_create_pool(shm_, fd, static_cast<int32_t>(size));
    if (pool == nullptr) {
        munmap(map, size);
        close(fd);
        return false;
    }
    struct wl_buffer* buffer =
        wl_shm_pool_create_buffer(pool, 0, width, height, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);  // 池已建立，映射跟着 map 活着
    if (buffer == nullptr) {
        munmap(map, size);
        return false;
    }
    slot.buffer = buffer;
    slot.pixels = static_cast<uint32_t*>(map);
    slot.map = map;
    slot.size = size;
    slot.width = width;
    slot.height = height;
    slot.busy = false;
    static const struct wl_buffer_listener listener = {on_buffer_release};
    wl_buffer_add_listener(buffer, &listener, &slot);
    return true;
}

void WaylandSurface::release_slot(Slot& slot) {
    if (slot.buffer != nullptr) {
        wl_buffer_destroy(slot.buffer);
        slot.buffer = nullptr;
    }
    if (slot.map != nullptr) {
        munmap(slot.map, slot.size);
        slot.map = nullptr;
    }
    slot.pixels = nullptr;
    slot.size = 0;
    slot.width = 0;
    slot.height = 0;
    slot.busy = false;
}
#endif

Surface WaylandSurface::begin(int width, int height) {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    current_ = nullptr;
    if (surface_ == nullptr || shm_ == nullptr || width <= 0 || height <= 0) {
        return Surface{};
    }
    Slot* chosen = nullptr;
    for (Slot& slot : slots_) {
        if (slot.busy) {
            continue;
        }
        if (ensure_slot(slot, width, height)) {
            chosen = &slot;
            break;
        }
    }
    if (chosen == nullptr) {
        // 两块都在合成器手里：复用第一块，最多闪一帧，好过整帧不画。
        chosen = &slots_[0];
        if (!ensure_slot(*chosen, width, height)) {
            return Surface{};
        }
    }
    current_ = chosen;
    return Surface(chosen->pixels, width, height, width);
#else
    (void)width;
    (void)height;
    return Surface{};
#endif
}

Surface WaylandSurface::frame() const {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    if (current_ == nullptr) {
        return Surface{};
    }
    return Surface(current_->pixels, current_->width, current_->height, current_->width);
#else
    return Surface{};
#endif
}

void WaylandSurface::commit() {
#if defined(__linux__) && defined(AETHERUI_ENABLE_WAYLAND)
    if (surface_ == nullptr || current_ == nullptr) {
        return;
    }
    current_->busy = true;
    wl_surface_attach(surface_, current_->buffer, 0, 0);
    wl_surface_damage_buffer(surface_, 0, 0, current_->width, current_->height);
    wl_surface_commit(surface_);
    wl_display_flush(display_);
#endif
}

}  // namespace aether
