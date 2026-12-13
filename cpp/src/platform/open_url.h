//! 用系统默认程序打开链接（「发现新版本」里的前往下载按钮）。

#pragma once

namespace aether {

/// 交给系统打开 URL；返回是否成功发起。
bool open_url(const char* url);

}  // namespace aether
