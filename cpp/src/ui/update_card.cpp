#include "ui/update_card.h"

#include <algorithm>

#include "platform/open_url.h"

namespace aether {

UpdateCard::UpdateCard() {
    button.label = "检查更新";
    button.on_click = [this] { begin_check(); };
    download.label = "前往下载";
    download.on_click = [this] { open_url(download_url_.c_str()); };
    status_ = std::string("当前版本 ") + version();
}

void UpdateCard::place(TextRenderer& text, const Theme& theme, float x, float y, float width,
                       float s) {
    button.measure(text, theme, s);
    const float height = std::max(button.rect.h, theme.caption.line_height * s);
    bounds = Rect{x, y, width, height};
    button.place(bounds.right() - button.rect.w, y + (height - button.rect.h) * 0.5f);
    if (!download_url_.empty()) {
        download.measure(text, theme, s);
        download.place(button.rect.x - 8.0f * s - download.rect.w,
                       y + (height - download.rect.h) * 0.5f);
    }
}

void UpdateCard::start() {
    if (!feed_.start()) {
        // 没有可用的 HTTP 客户端：直接用编进程序的条目比对。
        finish_check(builtin_changelog());
    }
}

void UpdateCard::begin_check() {
    status_ = "正在检查更新…";
    if (!feed_.start()) {
        finish_check(builtin_changelog());
    }
}

void UpdateCard::finish_check(const Changelog& log) {
    const bool newer = !log.latest.empty() && version_is_newer(log.latest, version());
    if (log.latest.empty()) {
        status_ = "无法检查更新";
    } else if (newer) {
        status_ = "发现新版本 " + log.latest + "（当前 " + version() + "）";
    } else {
        status_ = "已是最新版本 " + version();
    }
    // 只有确实有新版本时才给下载入口；链接取对应版本条目，没匹配上就用最新一条。
    download_url_.clear();
    if (newer) {
        for (const ChangelogEntry& entry : log.entries) {
            if (entry.version == log.latest) {
                download_url_ = entry.download;
                break;
            }
        }
        if (download_url_.empty() && !log.entries.empty()) {
            download_url_ = log.entries.front().download;
        }
    }
    if (on_changelog) {
        on_changelog(log);
    }
}

bool UpdateCard::update(Changelog& out) {
    const ChangelogFeed::Status st = feed_.poll(out);
    if (st == ChangelogFeed::Status::Pending) {
        return false;
    }
    finish_check(out);
    return st == ChangelogFeed::Status::Ready;
}

bool UpdateCard::hit_test(float x, float y) const { return bounds.contains(x, y); }

bool UpdateCard::handle_event(const Event& event, const UiContext& ui) {
    if (!download_url_.empty() && download.handle_event(event, ui)) {
        return true;
    }
    return button.handle_event(event, ui);
}

void UpdateCard::draw(const Context& ctx) const {
    button.draw(ctx);
    if (!download_url_.empty()) {
        download.draw(ctx);
    }
    const Theme& theme = ctx.theme;
    const float s = ctx.s;
    const float line = theme.caption.line_height * s;
    draw_text(ctx.painter, ctx.text, status_.c_str(), kFaceRegular, theme.caption.size * s, line,
              bounds.x, bounds.y + (bounds.h - line) * 0.5f, theme.text_secondary);
}

}  // namespace aether
