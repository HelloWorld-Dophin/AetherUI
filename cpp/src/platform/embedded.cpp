#include "platform/embedded.h"

#include <string>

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
    // 资源名比较区分大小写，而 rc.exe 会把名字转成大写（部分版本还会带上一层引号），
    // 所以这里先按大写查，查不到再试带引号的形式。
    std::string key;
    for (const char* p = name; *p != '\0'; ++p) {
        key.push_back(*p >= 'a' && *p <= 'z' ? static_cast<char>(*p - 'a' + 'A') : *p);
    }
    HRSRC info = FindResourceA(module, key.c_str(), RT_RCDATA);
    if (info == nullptr) {
        info = FindResourceA(module, ("\"" + key + "\"").c_str(), RT_RCDATA);
    }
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
