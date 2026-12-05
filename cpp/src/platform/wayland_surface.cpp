#include "platform/wayland_surface.h"

#if defined(__linux__)
// 用 memfd 建 shm 池：fd 关掉也不影响已经映射的页，合成器取的是同一块内存。
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cstring>

#include <wayland-client.h>
#endif

namespace aether {

#if defined(__linux__)
namespace {

constexpr uint32_t kBytesPerPixel = 4;

}  // namespace
#endif

WaylandSurface::WaylandSurface() = default;

WaylandSurface::~WaylandSurface() { destroy(); }

bool WaylandSurface::attach(void* display, void* surface) {
#if defined(__linux__)
    destroy();
    display_ = static_cast<struct wl_display*>(display);
    surface_ = static_cast<struct wl_surface*>(surface);
    if (display_ == nullptr || surface_ == nullptr) {
        display_ = nullptr;
        surface_ = nullptr;
        return false;
    }
    if (!bind_shm()) {
        destroy();
        return false;
    }
    // 像素缓冲按物理像素提交，缩放交给合成器按 1:1 处理。
    wl_surface_set_buffer_scale(surface_, 1);
    return true;
#else
    (void)display;
    (void)surface;
    return false;
#endif
}

void WaylandSurface::destroy() {
#if defined(__linux__)
    for (Slot& slot : slots_) {
        release_slot(slot);
    }
    current_ = nullptr;
    if (registry_ != nullptr) {
        wl_registry_destroy(registry_);
        registry_ = nullptr;
    }
    shm_ = nullptr;
    // display / surface 归 SDL 所有，这里只丢引用。
    surface_ = nullptr;
    display_ = nullptr;
#endif
}

#if defined(__linux__)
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
#if defined(__linux__)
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
#if defined(__linux__)
    if (current_ == nullptr) {
        return Surface{};
    }
    return Surface(current_->pixels, current_->width, current_->height, current_->width);
#else
    return Surface{};
#endif
}

void WaylandSurface::commit() {
#if defined(__linux__)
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
