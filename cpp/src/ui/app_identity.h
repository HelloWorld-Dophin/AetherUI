//! 应用身份：标题与图标（自绘标题栏、任务栏、Alt-Tab 共用同一份）。
//!
//! 放在 ui 层是因为标题栏、图标等控件都要读它；宿主窗口只负责把同一份值
//! 交给平台（任务栏图标 / 窗口标题），不另存一份，改一次全部生效。

#pragma once

#include <string>

#include "ui/app_icon.h"

namespace aether {

class AppIdentity {
public:
    /// 改标题；空指针按空串处理。
    static void set_title(const char* title);
    static const std::string& title();

    /// 改图标：内置 Fluent 图标名（如 `"SPARKLE"`）、`assets/` 下的 SVG 文件名
    /// 或绝对路径。返回是否解析成功；失败时保持原图标不变。
    static bool set_icon(const char* icon);
    static const AppIcon& icon();

    /// 标题 / 图标的修改计数，界面层比它就知道要不要重排版。
    static unsigned version();
};

}  // namespace aether
