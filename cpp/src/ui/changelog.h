//! 更新日志与版本检查：启动时从仓库拉取 changelog.json，取不到就用编进程序的内置条目。

#pragma once

#include <memory>
#include <string>
#include <vector>

namespace aether {

/// 当前应用版本号（与发布版本一致，供「检查更新」比对）。
const char* app_version();

/// 一条更新日志（对应 changelog.json 里的一项）。
struct ChangelogEntry {
    std::string version;
    std::string date;
    std::string summary;
    /// 该版本的下载页（Gitee 发行版）；留空表示没有可跳转的地址。
    std::string download;
};

/// 远端 changelog.json 的内容：最新版本号 + 全部条目。
struct Changelog {
    std::string latest;
    std::vector<ChangelogEntry> entries;
};

/// 编进程序的更新日志（远端不可达 / 解析失败时使用，最新的在前）。
const Changelog& builtin_changelog();

/// 解析 changelog.json 正文：{"format":1,"latest":"0.1.5","entries":[...]}。
bool parse_changelog(const std::string& json, Changelog& out);

/// `latest` 是否比 `current` 新（按 x.y.z 逐段比较数字）。
bool version_is_newer(const std::string& latest, const std::string& current);

/// 后台线程拉取远端更新日志；完成后会 `frame::request()` 唤醒一次重绘，
/// 主线程在绘制时 poll() 取结果，不需要宿主定时轮询。
class ChangelogFeed {
public:
    enum class Status { Pending, Ready, Failed };

    ChangelogFeed();
    ~ChangelogFeed();
    ChangelogFeed(const ChangelogFeed&) = delete;
    ChangelogFeed& operator=(const ChangelogFeed&) = delete;

    /// 发起一次拉取（已在拉取时直接返回 true）；没有可用的 HTTP 客户端时返回 false。
    bool start();

    /// 每次绘制调用：Ready 时把结果移到 `out` 并复位；Failed 只报一次。
    Status poll(Changelog& out);

private:
    struct State;
    std::shared_ptr<State> state_;
};

}  // namespace aether
