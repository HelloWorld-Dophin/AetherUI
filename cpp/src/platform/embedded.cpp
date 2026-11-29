#include "platform/embedded.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace aether {

bool embedded_asset(const char* name, EmbeddedAsset& out) {
#ifdef _WIN32
    if (name == nullptr) {
        return false;
    }
    HMODULE module = GetModuleHandleW(nullptr);
    if (module == nullptr) {
        return false;
    }
    // 资源以文件名（含扩展名）为键，类型统一为 RCDATA。
    const HRSRC info = FindResourceA(module, name, RT_RCDATA);
    if (info == nullptr) {
        return false;
    }
    const HGLOBAL handle = LoadResource(module, info);
    if (handle == nullptr) {
        return false;
    }
    const void* data = LockResource(handle);
    const DWORD size = SizeofResource(module, info);
    if (data == nullptr || size == 0) {
        return false;
    }
    out.data = data;
    out.size = static_cast<size_t>(size);
    return true;
#else
    (void)name;
    (void)out;
    return false;
#endif
}

}  // namespace aether
