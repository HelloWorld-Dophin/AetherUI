#include "platform/http.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>

#include <string>
#elif defined(AETHERUI_HAVE_CURL)
#include <curl/curl.h>
#include <dlfcn.h>

#include <string>
#endif

namespace aether {

#ifdef _WIN32
namespace {

std::wstring widen(const std::string& value) {
    if (value.empty()) {
        return std::wstring();
    }
    const int length = static_cast<int>(value.size());
    const int need = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), length, nullptr, 0);
    if (need <= 0) {
        return std::wstring();
    }
    std::wstring wide(static_cast<size_t>(need), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), length, wide.data(), need);
    return wide;
}

/// 响应体上限：更新日志只有几 KB，畸形响应不该把内存吃满。
constexpr size_t kMaxBody = 4u * 1024u * 1024u;

std::string win_get(const std::string& url, int timeout_ms) {
    const std::wstring wide = widen(url);
    if (wide.empty()) {
        return std::string();
    }

    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = static_cast<DWORD>(-1);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wide.c_str(), static_cast<DWORD>(wide.size()), 0, &parts)) {
        return std::string();
    }
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength > 0) {
        path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    }
    if (path.empty()) {
        path = L"/";
    }

    HINTERNET session = WinHttpOpen(L"AetherUI/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) {
        return std::string();
    }
    WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);

    std::string body;
    HINTERNET connection = WinHttpConnect(session, host.c_str(), parts.nPort, 0);
    if (connection != nullptr) {
        const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET request = WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               flags);
        if (request != nullptr) {
            DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
            WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));

            if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr)) {
                DWORD status = 0;
                DWORD size = sizeof(status);
                if (WinHttpQueryHeaders(request,
                                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                        WINHTTP_NO_HEADER_INDEX) &&
                    status == 200) {
                    DWORD available = 0;
                    while (WinHttpQueryDataAvailable(request, &available) && available > 0 &&
                           body.size() < kMaxBody) {
                        std::string chunk(static_cast<size_t>(available), '\0');
                        DWORD read = 0;
                        if (!WinHttpReadData(request, chunk.data(), available, &read) || read == 0) {
                            break;
                        }
                        body.append(chunk.data(), read);
                    }
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connection);
    }
    WinHttpCloseHandle(session);
    return body;
}

}  // namespace
#elif defined(AETHERUI_HAVE_CURL)
namespace {

/// 运行时才 dlopen 取 libcurl：ELF 里不写 libcurl 依赖，deb 就不会带上 Ubuntu 的
/// libcurl4t64 这类发行版特定包名，直接用系统自带的那份；没有就退回内置更新日志。
struct CurlApi {
    CURL* (*init)(void) = nullptr;
    CURLcode (*setopt)(CURL*, CURLoption, ...) = nullptr;
    CURLcode (*perform)(CURL*) = nullptr;
    CURLcode (*getinfo)(CURL*, CURLINFO, ...) = nullptr;
    void (*cleanup)(CURL*) = nullptr;
};

const CurlApi& curl_api() {
    static const CurlApi api = [] {
        CurlApi loaded;
        for (const char* name : {"libcurl.so.4", "libcurl.so"}) {
            void* handle = dlopen(name, RTLD_LAZY | RTLD_LOCAL);
            if (handle == nullptr) {
                continue;
            }
            loaded.init = reinterpret_cast<CURL* (*)(void)>(dlsym(handle, "curl_easy_init"));
            loaded.setopt = reinterpret_cast<CURLcode (*)(CURL*, CURLoption, ...)>(
                dlsym(handle, "curl_easy_setopt"));
            loaded.perform =
                reinterpret_cast<CURLcode (*)(CURL*)>(dlsym(handle, "curl_easy_perform"));
            loaded.getinfo = reinterpret_cast<CURLcode (*)(CURL*, CURLINFO, ...)>(
                dlsym(handle, "curl_easy_getinfo"));
            loaded.cleanup = reinterpret_cast<void (*)(CURL*)>(dlsym(handle, "curl_easy_cleanup"));
            if (loaded.init != nullptr && loaded.setopt != nullptr && loaded.perform != nullptr &&
                loaded.getinfo != nullptr && loaded.cleanup != nullptr) {
                return loaded;
            }
            dlclose(handle);
            loaded = CurlApi{};
        }
        return CurlApi{};
    }();
    return api;
}

std::string curl_get(const std::string& url, int timeout_ms) {
    const CurlApi& api = curl_api();
    if (api.init == nullptr) {
        return std::string();
    }
    CURL* curl = api.init();
    if (curl == nullptr) {
        return std::string();
    }
    std::string body;
    api.setopt(curl, CURLOPT_URL, url.c_str());
    api.setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    api.setopt(curl, CURLOPT_MAXREDIRS, 5L);
    api.setopt(curl, CURLOPT_NOSIGNAL, 1L);
    api.setopt(curl, CURLOPT_USERAGENT, "AetherUI/1.0");
    api.setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeout_ms));
    api.setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(timeout_ms));
    api.setopt(curl, CURLOPT_WRITEFUNCTION,
               +[](char* data, size_t size, size_t count, void* user) -> size_t {
                   static_cast<std::string*>(user)->append(data, size * count);
                   return size * count;
               });
    api.setopt(curl, CURLOPT_WRITEDATA, &body);

    const CURLcode code = api.perform(curl);
    long status = 0;
    api.getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    api.cleanup(curl);
    if (code != CURLE_OK || status != 200) {
        return std::string();
    }
    return body;
}

}  // namespace
#endif

bool http_available() {
#if defined(_WIN32)
    return true;
#elif defined(AETHERUI_HAVE_CURL)
    return curl_api().init != nullptr;
#else
    return false;
#endif
}

std::string http_get(const std::string& url, int timeout_ms) {
#ifdef _WIN32
    return win_get(url, timeout_ms);
#elif defined(AETHERUI_HAVE_CURL)
    return curl_get(url, timeout_ms);
#else
    (void)url;
    (void)timeout_ms;
    return std::string();
#endif
}

}  // namespace aether
