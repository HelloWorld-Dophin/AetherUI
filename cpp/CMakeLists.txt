cmake_minimum_required(VERSION 3.20)

project(AetherUI LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W3 /MP)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# ---------------------------------------------------------------- SDL3（静态）
# 只用到窗口 / 输入 / 输入法 / CPU 窗口表面，不创建任何 GPU 渲染器。
# Wayland 支持单独开关：Wayland 版用 wl_shm 自己上屏、拖动交给合成器；
# X11 版关掉它，不要求 wayland 依赖，走 SDL 原来的表面路径。
option(AETHERUI_WAYLAND "启用 Wayland 原生上屏（Linux）" ON)
if(AETHERUI_WAYLAND AND UNIX AND NOT APPLE)
    # SDL 3.2.0 的 Wayland 事件处理把命中测试的调用点漏了按键状态判断：松开左键时
    # 会再用 release 的 serial 发一次 xdg_toplevel_move，合成器随之进入「没有按键的
    # 拖动」，窗口一直跟着鼠标，直到下一次按键才结束。这里只给按下补上 state 判断。
    # third_party 不入库，所以补丁在配置期对下载下来的源码做幂等替换。
    set(AETHERUI_SDL_WAYLAND_EVENTS
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/SDL/src/video/wayland/SDL_waylandevents.c")
    if(EXISTS "${AETHERUI_SDL_WAYLAND_EVENTS}")
        set(AETHERUI_WL_HITTEST_PATCHED
"        if (state && sdl_button == SDL_BUTTON_LEFT &&
            ProcessHitTest(input->pointer_focus, input->seat, input->sx_w, input->sy_w, serial)) {")
        set(AETHERUI_WL_HITTEST_ORIGINAL
"        if (sdl_button == SDL_BUTTON_LEFT &&
            ProcessHitTest(input->pointer_focus, input->seat, input->sx_w, input->sy_w, serial)) {")
        file(READ "${AETHERUI_SDL_WAYLAND_EVENTS}" AETHERUI_WL_EVENTS_SRC)
        string(FIND "${AETHERUI_WL_EVENTS_SRC}" "${AETHERUI_WL_HITTEST_PATCHED}"
               AETHERUI_WL_PATCHED_POS)
        if(AETHERUI_WL_PATCHED_POS EQUAL -1)
            string(FIND "${AETHERUI_WL_EVENTS_SRC}" "${AETHERUI_WL_HITTEST_ORIGINAL}"
                   AETHERUI_WL_ORIGINAL_POS)
            if(AETHERUI_WL_ORIGINAL_POS EQUAL -1)
                message(FATAL_ERROR
                    "SDL 的命中测试调用点与预期不符，无法打 Wayland 拖动补丁："
                    "${AETHERUI_SDL_WAYLAND_EVENTS}")
            endif()
            string(REPLACE "${AETHERUI_WL_HITTEST_ORIGINAL}" "${AETHERUI_WL_HITTEST_PATCHED}"
                   AETHERUI_WL_EVENTS_SRC "${AETHERUI_WL_EVENTS_SRC}")
            file(WRITE "${AETHERUI_SDL_WAYLAND_EVENTS}" "${AETHERUI_WL_EVENTS_SRC}")
        endif()
    endif()
endif()

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_TESTS_LINK_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/SDL EXCLUDE_FROM_ALL)

# SDL 的 Wayland 检测是「静默失败」：pkg-config 找不到 wayland-client / wayland-egl /
# wayland-cursor / egl / xkbcommon，或者 PATH 里没有 wayland-scanner 时，它只是不编
# Wayland 后端，出包照样成功，直到在 Wayland 会话里启动才报 "No available video device"。
# 这里把检查前置：没编进 Wayland 就在配置期失败，别等用户装上才发现。
if(AETHERUI_WAYLAND AND UNIX AND NOT APPLE)
    if(NOT EXISTS "${SDL3_BINARY_DIR}/wayland-generated-protocols")
        message(FATAL_ERROR
            "SDL3 没有启用 Wayland。请安装：libwayland-dev libegl-dev libxkbcommon-dev "
            "libdecor-0-dev wayland-protocols，并确认 wayland-scanner 在 PATH 中。")
    endif()
endif()

# ------------------------------------------------------------- FreeType（静态）
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
add_subdirectory(third_party/freetype EXCLUDE_FROM_ALL)

# ------------------------------------------------------------- lunasvg（静态）
# SVG 解析 + 光栅化：图标与外部 .svg 图标都走这一条路径。
set(LUNASVG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lunasvg)
file(GLOB LUNASVG_SOURCES CONFIGURE_DEPENDS
    ${LUNASVG_DIR}/source/*.cpp
    ${LUNASVG_DIR}/plutovg/source/*.c)
add_library(lunasvg STATIC ${LUNASVG_SOURCES})
target_include_directories(lunasvg PUBLIC
    ${LUNASVG_DIR}/include
    ${LUNASVG_DIR}/plutovg/include
    ${LUNASVG_DIR}/source
    ${LUNASVG_DIR}/plutovg/source)
target_compile_definitions(lunasvg PUBLIC LUNASVG_BUILD_STATIC PLUTOVG_BUILD_STATIC)

if(TARGET SDL3::SDL3)
    set(AETHERUI_SDL_TARGET SDL3::SDL3)
elseif(TARGET SDL3-static)
    set(AETHERUI_SDL_TARGET SDL3-static)
else()
    message(FATAL_ERROR "找不到 SDL3 目标")
endif()

# --------------------------------------------------------------------- 主程序
add_executable(aetherui
    src/app/main.cpp
    src/app/app.cpp
    src/ui/changelog.cpp
    src/ui/update_card.cpp
    src/app/gallery.cpp
    src/gfx/surface.cpp
    src/gfx/raster.cpp
    src/gfx/painter.cpp
    src/platform/http.cpp
    src/platform/open_url.cpp
    src/platform/window.cpp
    src/platform/wayland_surface.cpp
    src/platform/distro.cpp
    src/platform/embedded.cpp
    src/platform/paths.cpp
    src/platform/clipboard.cpp
    src/text/font_pack.cpp
    src/text/font.cpp
    src/ui/theme.cpp
    src/ui/theme_manager.cpp
    src/ui/widget.cpp
    src/ui/label.cpp
    src/ui/card.cpp
    src/ui/focus.cpp
    src/ui/icons.cpp
    src/ui/icon_svg_data.cpp
    src/ui/app_icon.cpp
    src/ui/button.cpp
    src/ui/icon_tile.cpp
    src/ui/toggle_switch.cpp
    src/ui/check_box.cpp
    src/ui/radio_button.cpp
    src/ui/slider.cpp
    src/ui/progress_bar.cpp
    src/ui/canvas.cpp
    src/ui/color_button.cpp
    src/ui/text_box.cpp
    src/ui/number_box.cpp
    src/ui/dropdown.cpp
    src/ui/overlay.cpp
    src/ui/context_menu.cpp
    src/ui/navigation.cpp
    src/ui/scroll_bar.cpp
    src/ui/scroll_view.cpp
    src/ui/app_identity.cpp
    src/ui/title_bar.cpp
)

target_include_directories(aetherui PRIVATE src)
target_link_libraries(aetherui PRIVATE ${AETHERUI_SDL_TARGET} freetype lunasvg)

# Wayland 下像素直接走 wl_shm 提交给合成器：SDL 3.2 的窗口表面会退化成 EGL/dmabuf，
# treeland 导入失败会断开连接。只用到 wayland-client 的核心协议，无需 scanner 生成。
if(AETHERUI_WAYLAND AND UNIX AND NOT APPLE)
    target_link_libraries(aetherui PRIVATE wayland-client)
    target_compile_definitions(aetherui PRIVATE AETHERUI_ENABLE_WAYLAND=1)
endif()

# Windows 下不弹控制台窗口：用窗口子系统，入口点仍是 main（/ENTRY:mainCRTStartup）。
if(MSVC)
    target_link_options(aetherui PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
endif()

# --------------------------------------------------- 字体解压（gzip，无外部依赖）
# 字体的 .ttf.gz 在运行期解压：复用 FreeType 自带的 zlib（inflate + 校验和），
# 不额外引入 zlib 依赖，Windows / Linux 同一份代码。
set(AETHERUI_ZLIB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/src/gzip")
if(EXISTS "${AETHERUI_ZLIB_DIR}/inflate.c")
    target_sources(aetherui PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/text/zlib_inflate.c"
        "${AETHERUI_ZLIB_DIR}/zutil.c"
        "${AETHERUI_ZLIB_DIR}/adler32.c"
        "${AETHERUI_ZLIB_DIR}/crc32.c")
    target_include_directories(aetherui PRIVATE "${AETHERUI_ZLIB_DIR}")
else()
    message(WARNING "未找到 FreeType 自带的 zlib：字体解压不可用（${AETHERUI_ZLIB_DIR}）")
endif()

# ------------------------------------------------------- HTTPS（更新日志拉取）
# 启动时从仓库拉 changelog.json：Windows 直接用系统的 WinHTTP，Linux 运行时 dlopen libcurl。
# 不链接 libcurl：这样 deb 只需系统自带的那份，不会带出 libcurl4t64 这类发行版特定依赖。
# 没装开发包也能编，只是拿不到远端日志（退回内置条目）。
if(WIN32)
    target_link_libraries(aetherui PRIVATE winhttp)
elseif(UNIX AND NOT APPLE)
    # 代码里用了 std::thread 拉更新日志，老工具链需要显式连 pthread。
    find_package(Threads REQUIRED)
    target_link_libraries(aetherui PRIVATE Threads::Threads)
    find_package(CURL)
    if(CURL_FOUND)
        target_include_directories(aetherui PRIVATE ${CURL_INCLUDE_DIRS})
        target_compile_definitions(aetherui PRIVATE AETHERUI_HAVE_CURL=1)
        target_link_libraries(aetherui PRIVATE ${CMAKE_DL_LIBS})
    else()
        message(STATUS "未找到 libcurl 头文件：只显示内置更新日志（Ubuntu/deepin 装 libcurl4-openssl-dev）")
    endif()
endif()

# 安装名：X11 版与 Wayland 版用不同名字（aetherui / aetherui-wayland），可同时安装。
set(AETHERUI_INSTALL_NAME "aetherui" CACHE STRING "安装后的可执行文件名与 /usr/share 目录名")

# 字体与 assets 目录：源码树运行时用默认值，打 deb 时用 -D 覆盖成安装路径。
set(AETHERUI_FONT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../assets/fonts"
    CACHE PATH "字体目录（运行时回退路径）")
set(AETHERUI_ASSET_DIR "${CMAKE_INSTALL_PREFIX}/share/${AETHERUI_INSTALL_NAME}"
    CACHE PATH "assets 根目录（运行时回退路径）")
target_compile_definitions(aetherui PRIVATE
    AETHERUI_FONT_DIR="${AETHERUI_FONT_DIR}"
    AETHERUI_ASSET_DIR="${AETHERUI_ASSET_DIR}")

# ------------------------------------------ Windows 资源（exe 图标 / 内嵌字体）
# 图标一律编进 exe（资源管理器、任务栏、Alt+Tab 都用它）；
# 打开 AETHERUI_BUNDLE_ASSETS 后字体也以 RCDATA 编进去，运行期不需要旁边的 assets 目录。
option(AETHERUI_BUNDLE_ASSETS "把内置资源编译进 exe（Windows 单文件）" OFF)
if(WIN32)
    set(AETHERUI_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/aetherui.ico")
    if(NOT EXISTS "${AETHERUI_ICON_FILE}")
        message(FATAL_ERROR "应用图标缺失：${AETHERUI_ICON_FILE}")
    endif()
    string(REPLACE "/" "\\\\" aetherui_icon_rc "${AETHERUI_ICON_FILE}")
    set(AETHERUI_RC_LINES
        "// 由 CMake 生成：1 号图标供资源管理器 / 任务栏使用，字体按文件名作为 RCDATA。\n")
    string(APPEND AETHERUI_RC_LINES "1 ICON \"${aetherui_icon_rc}\"\n")

    if(AETHERUI_BUNDLE_ASSETS)
        set(AETHERUI_BUNDLED_FONTS
            SarasaUiSC-Regular.ttf
            SarasaUiSC-Light.ttf
            SarasaUiSC-SemiBold.ttf
            NotoSansSymbols2-Regular.ttf
            NotoEmoji-Regular.ttf)
        foreach(font ${AETHERUI_BUNDLED_FONTS})
            # 字体以 gzip 存（约减半），运行期由 text/font_pack 解压到内存。
            set(font_path "${AETHERUI_FONT_DIR}/${font}.gz")
            if(NOT EXISTS "${font_path}")
                message(FATAL_ERROR "打包字体缺失：${font_path}（先用 gzip -9 生成 .ttf.gz）")
            endif()
            string(REPLACE "/" "\\\\" font_path_rc "${font_path}")
            string(APPEND AETHERUI_RC_LINES "\"${font}.gz\" RCDATA \"${font_path_rc}\"\n")
        endforeach()
        target_compile_definitions(aetherui PRIVATE AETHERUI_BUNDLED_ASSETS=1)
        message(STATUS "单文件模式：字体（gzip）已编入 exe")
    endif()

    set(AETHERUI_RC_FILE "${CMAKE_CURRENT_BINARY_DIR}/windows_resources.rc")
    file(WRITE "${AETHERUI_RC_FILE}" "${AETHERUI_RC_LINES}")
    target_sources(aetherui PRIVATE "${AETHERUI_RC_FILE}")
endif()

# ------------------------------------------------------------------ 安装（打包）
include(GNUInstallDirs)
# install(TARGETS) 没法改名，用 PROGRAMS 装同一份二进制并重命名。
install(PROGRAMS $<TARGET_FILE:aetherui> DESTINATION ${CMAKE_INSTALL_BINDIR}
        RENAME ${AETHERUI_INSTALL_NAME})
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../assets/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/${AETHERUI_INSTALL_NAME}/assets
        # 只装 `.ttf.gz`：裸 ttf 留在源码树，安装包体积减半。
        PATTERN "fonts/*.ttf" EXCLUDE)
