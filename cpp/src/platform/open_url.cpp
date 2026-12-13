#include "platform/open_url.h"

#if defined(_WIN32)
#include <windows.h>

#include <shellapi.h>
#else
#include <unistd.h>
#endif

namespace aether {

bool open_url(const char* url) {
    if (url == nullptr || url[0] == '\0') {
        return false;
    }
#if defined(_WIN32)
    // ShellExecuteW 只吃宽字符，这里按 UTF-8 转一次（链接里可能有中文）。
    const int need = MultiByteToWideChar(CP_UTF8, 0, url, -1, nullptr, 0);
    if (need <= 0) {
        return false;
    }
    wchar_t* wide = static_cast<wchar_t*>(HeapAlloc(GetProcessHeap(), 0,
                                                    static_cast<SIZE_T>(need) * sizeof(wchar_t)));
    if (wide == nullptr) {
        return false;
    }
    const int written = MultiByteToWideChar(CP_UTF8, 0, url, -1, wide, need);
    bool ok = false;
    if (written > 0) {
        const HINSTANCE result =
            ShellExecuteW(nullptr, L"open", wide, nullptr, nullptr, SW_SHOWNORMAL);
        ok = reinterpret_cast<INT_PTR>(result) > 32;
    }
    HeapFree(GetProcessHeap(), 0, wide);
    return ok;
#else
    // Wayland / X11 通用：交给 xdg-open；桌面环境没装时退回 gio。
    const pid_t pid = fork();
    if (pid == 0) {
        execlp("xdg-open", "xdg-open", url, static_cast<char*>(nullptr));
        execlp("gio", "gio", "open", url, static_cast<char*>(nullptr));
        _exit(127);
    }
    return pid > 0;
#endif
}

}  // namespace aether
