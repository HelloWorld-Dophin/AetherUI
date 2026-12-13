//! UpdateCard：可复用的「检查更新」扩展控件。
//!
//! 自己负责三件事：后台拉取仓库里的 `changelog.json`、把远端 `latest` 与当前版本比对、
//! 画一行「状态文字 + 检查更新按钮」。使用方只需要摆放它、转发事件、每帧调一次
//! `update()`，拿到新日志时用现成的 Label / ScrollView 去渲染条目。

#pragma once

#include <functional>
#include <string>

#include "ui/button.h"
#include "ui/changelog.h"
#include "ui/widget.h"

namespace aether {

struct UpdateCard : Widget {
    Rect bounds;
    /// 当前版本号；留空时用 `app_version()`。
    std::string current_version;
    /// 右侧按钮（默认文案「检查更新」，可替换样式）。
    Button button;
    /// 「前往下载」按钮：只有发现新版本、且远端条目给了 `download` 地址时才出现。
    Button download;
    /// 拿到远端日志 / 本地回退日志时回调（`Ready` 与启动时的内置条目都会触发）。
    std::function<void(const Changelog&)> on_changelog;

    UpdateCard();

    /// 摆放：`width` 为整行宽度，按钮靠右、状态文字占左侧。
    void place(TextRenderer& text, const Theme& theme, float x, float y, float width, float s);
    /// 启动时调一次：后台拉取远端日志（失败不影响内置条目比对）。
    void start();

    /// 每次绘制调一次：应用后台结果；返回 true 表示这次拿到了新日志。
    /// 后台拉完会自己 `frame::request()`，宿主不需要定时轮询。
    bool update(Changelog& out);
    /// 当前状态文案（已是最新 / 发现新版本 / 正在检查 / 无法检查）。
    const std::string& status_text() const { return status_; }

    bool hit_test(float x, float y) const override;
    bool handle_event(const Event& event, const UiContext& ui) override;
    void draw(const Context& ctx) const;

private:
    void begin_check();
    void finish_check(const Changelog& log);
    std::string version() const { return current_version.empty() ? app_version() : current_version; }

    ChangelogFeed feed_;
    std::string status_;
    std::string download_url_;
};

}  // namespace aether
