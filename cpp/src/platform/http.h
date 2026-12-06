//! HTTP 客户端：只服务「启动时拉一份更新日志」这类一次性 GET。
//! Windows 走系统 WinHTTP，Linux 走 libcurl；两者都没编进来时返回空串。

#pragma once

#include <string>

namespace aether {

/// 是否编进了可用的 HTTPS 客户端。
bool http_available();

/// 同步 GET 文本：会阻塞当前线程（调用方自己放到后台线程里）。
/// 网络错误或状态码不是 200 时返回空串。
std::string http_get(const std::string& url, int timeout_ms);

}  // namespace aether
