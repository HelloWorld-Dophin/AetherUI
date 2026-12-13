#include "ui/changelog.h"

#include <mutex>
#include <thread>
#include <utility>

#include "platform/http.h"
#include "ui/widget.h"  // frame::request：后台结果到了主动要一帧

namespace aether {
namespace {

/// 拉取顺序：Gitee 的文件接口（raw 域名在部分网络下会被重置，接口和网页同一台服务器），
/// 其次是 Gitee / GitHub 的 raw 地址（走 CDN，能直连的地方更快）。
const char* const kSources[] = {
    "https://gitee.com/api/v5/repos/kelvinxi/AetherUI/contents/changelog.json",
    "https://gitee.com/kelvinxi/AetherUI/raw/main/changelog.json",
    "https://raw.githubusercontent.com/HelloWorld-Dophin/AetherUI/main/changelog.json",
};

constexpr int kTimeoutMs = 8000;
constexpr int kMaxDepth = 32;

// ------------------------------------------------------------------ 极简 JSON
// 只为 changelog.json 与文件接口的外层服务：对象 / 数组 / 字符串数字布尔 / null。
// 不追求通用性，但要求遇到畸形输入能失败返回，不抛异常、不越界。
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    const Json* member(const char* key) const {
        for (const auto& entry : members) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }
};

void append_utf8(std::string& out, unsigned int code) {
    if (code <= 0x7F) {
        out.push_back(static_cast<char>(code));
    } else if (code <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

class JsonReader {
public:
    explicit JsonReader(const std::string& source) : src_(source) {}

    bool read(Json& out, int depth = 0) {
        if (depth > kMaxDepth) {
            return false;
        }
        skip_space();
        if (pos_ >= src_.size()) {
            return false;
        }
        switch (src_[pos_]) {
            case '{':
                return read_object(out, depth);
            case '[':
                return read_array(out, depth);
            case '"':
                out.type = Json::Type::String;
                return read_string(out.text);
            case 't':
            case 'f':
            case 'n':
                return read_literal(out);
            default:
                return read_number(out);
        }
    }

    bool at_end() {
        skip_space();
        return pos_ >= src_.size();
    }

private:
    void skip_space() {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                break;
            }
            ++pos_;
        }
    }

    bool read_object(Json& out, int depth) {
        out.type = Json::Type::Object;
        ++pos_;
        skip_space();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (pos_ < src_.size()) {
            skip_space();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                return false;
            }
            std::string key;
            if (!read_string(key)) {
                return false;
            }
            skip_space();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                return false;
            }
            ++pos_;
            Json value;
            if (!read(value, depth + 1)) {
                return false;
            }
            out.members.emplace_back(std::move(key), std::move(value));
            skip_space();
            if (pos_ >= src_.size()) {
                return false;
            }
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }

    bool read_array(Json& out, int depth) {
        out.type = Json::Type::Array;
        ++pos_;
        skip_space();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (pos_ < src_.size()) {
            Json value;
            if (!read(value, depth + 1)) {
                return false;
            }
            out.items.push_back(std::move(value));
            skip_space();
            if (pos_ >= src_.size()) {
                return false;
            }
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }

    bool read_hex4(unsigned int& out) {
        if (pos_ + 4 > src_.size()) {
            return false;
        }
        unsigned int value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<unsigned int>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<unsigned int>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<unsigned int>(c - 'A' + 10);
            } else {
                return false;
            }
        }
        out = value;
        return true;
    }

    bool read_string(std::string& out) {
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                ++pos_;
                continue;
            }
            ++pos_;
            if (pos_ >= src_.size()) {
                return false;
            }
            const char escape = src_[pos_++];
            switch (escape) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(escape);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    unsigned int code = 0;
                    if (!read_hex4(code)) {
                        return false;
                    }
                    // UTF-16 代理对：再读一个 \uXXXX 拼成完整码点。
                    if (code >= 0xD800 && code <= 0xDBFF) {
                        if (pos_ + 1 >= src_.size() || src_[pos_] != '\\' ||
                            src_[pos_ + 1] != 'u') {
                            return false;
                        }
                        pos_ += 2;
                        unsigned int low = 0;
                        if (!read_hex4(low) || low < 0xDC00 || low > 0xDFFF) {
                            return false;
                        }
                        code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    }
                    append_utf8(out, code);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    bool read_literal(Json& out) {
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.type = Json::Type::Bool;
            out.text = "true";
            return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.type = Json::Type::Bool;
            out.text = "false";
            return true;
        }
        if (src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.type = Json::Type::Null;
            return true;
        }
        return false;
    }

    bool read_number(Json& out) {
        const size_t begin = pos_;
        bool digits = false;
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            const bool part = (c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' ||
                              c == 'e' || c == 'E';
            if (!part) {
                break;
            }
            if (c >= '0' && c <= '9') {
                digits = true;
            }
            ++pos_;
        }
        if (!digits) {
            return false;
        }
        out.type = Json::Type::Number;
        out.text = src_.substr(begin, pos_ - begin);
        return true;
    }

    const std::string& src_;
    size_t pos_ = 0;
};

bool read_json(const std::string& source, Json& out) {
    size_t begin = 0;
    // 手工编辑过的文件可能带 UTF-8 BOM，先跳过。
    if (source.size() >= 3 && static_cast<unsigned char>(source[0]) == 0xEF &&
        static_cast<unsigned char>(source[1]) == 0xBB &&
        static_cast<unsigned char>(source[2]) == 0xBF) {
        begin = 3;
    }
    const std::string text = begin == 0 ? source : source.substr(begin);
    JsonReader reader(text);
    if (!reader.read(out)) {
        return false;
    }
    return reader.at_end();
}

std::string base64_decode(const std::string& input) {
    std::string out;
    int buffer = 0;
    int bits = 0;
    for (char c : input) {
        if (c == '=') {
            break;
        }
        int value = -1;
        if (c >= 'A' && c <= 'Z') {
            value = c - 'A';
        } else if (c >= 'a' && c <= 'z') {
            value = c - 'a' + 26;
        } else if (c >= '0' && c <= '9') {
            value = c - '0' + 52;
        } else if (c == '+' || c == '-') {
            value = 62;
        } else if (c == '/' || c == '_') {
            value = 63;
        }
        if (value < 0) {
            continue;  // 换行等分隔符直接跳过
        }
        buffer = (buffer << 6) | value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

/// 文件接口返回的是外层包（"encoding":"base64","content":"..."），取出里面的正文。
bool unwrap_file_api(const std::string& body, std::string& out) {
    Json root;
    if (!read_json(body, root) || root.type != Json::Type::Object) {
        return false;
    }
    const Json* content = root.member("content");
    if (content == nullptr || content->type != Json::Type::String) {
        return false;
    }
    const Json* encoding = root.member("encoding");
    out = encoding != nullptr && encoding->type == Json::Type::String &&
                  encoding->text == "base64"
              ? base64_decode(content->text)
              : content->text;
    return !out.empty();
}

}  // namespace

struct ChangelogFeed::State {
    std::mutex mutex;
    Changelog data;
    ChangelogFeed::Status status = ChangelogFeed::Status::Pending;
    bool running = false;
};

const char* app_version() { return "0.1.7"; }

bool version_is_newer(const std::string& latest, const std::string& current) {
    // 按非数字切段（"0.1.5" → 0,1,5），逐段比数字；缺的段按 0 算。
    const auto split = [](const std::string& value) {
        std::vector<int> parts;
        int number = 0;
        bool digits = false;
        for (char c : value) {
            if (c >= '0' && c <= '9') {
                number = number * 10 + (c - '0');
                digits = true;
            } else if (digits) {
                parts.push_back(number);
                number = 0;
                digits = false;
            }
        }
        if (digits) {
            parts.push_back(number);
        }
        return parts;
    };
    const std::vector<int> a = split(latest);
    const std::vector<int> b = split(current);
    const size_t count = a.size() > b.size() ? a.size() : b.size();
    for (size_t i = 0; i < count; ++i) {
        const int left = i < a.size() ? a[i] : 0;
        const int right = i < b.size() ? b[i] : 0;
        if (left != right) {
            return left > right;
        }
    }
    // 数字段相同再比后缀：修订版（如 0.1.5-fix）比不带后缀的 0.1.5 更新，
    // 字符串比较正好满足（"0.1.5-fix" > "0.1.5"），两个都带后缀时按名字排。
    return latest > current;
}

const Changelog& builtin_changelog() {
    // 最新的在前；远端拉不到时就用这一份。
    static const Changelog kBuiltin = {
        "0.1.8",
        {
            {"0.1.8", "2026-12-13",
             "修复下拉框点不开：浮层宿主在派发点击前用「面板是否可见」做了过滤，而闭合状态"
             "的下拉框本来就不可见，点击被整条跳过——可见性现在只管绘制。同时修掉切页后旧"
             "坐标残留导致的误命中。发布流程调整：Actions 不再往 Gitee 推送（跨境传 40MB "
             "附件会被限速到十几分钟传不完），发行版与 changelog.json 改由本机脚本 "
             "packaging/publish-gitee.ps1 上传。",
             "https://gitee.com/kelvinxi/AetherUI/releases/tag/v0.1.8"},
            {"0.1.7", "2026-12-12",
             "新增浮层体系（Overlay / OverlayHost）：下拉面板与右键菜单画在所有页面内容之上，"
             "不再被内容区或滚动视口裁剪，点空白 / Esc 统一收起。新增右键菜单控件与输入框右键"
             "菜单：内置粘贴 / 复制 / 剪切 / 全选（自带图标，可逐项开关，粘贴仅在剪贴板有文本时"
             "出现），支持追加自定义项，弹出为 167ms 淡入 + 滑入（Fluent Direct Entrance）。"
             "输入框新增字体设置（字号 / 字重 / 斜体），光标、选区、输入法锚点同步跟随。"
             "App 对标 Qt：exec / quit / post / process_events / exit_code，新增 set_title / "
             "set_icon / set_size / set_resizable / set_min_size，窗口拖动、边框、图标全部收进库内。"
             "新增 app_identity（标题 / 图标 / 版本单一来源）与 UpdateCard 检查更新控件。"
             "字体改为 gzip 内嵌 + 运行时解压，Windows 单文件 exe 从 75MB 降到 40MB，"
             "deb 数据量从 71.8MB 降到 36.4MB。空闲时停等事件不再空转，空闲 CPU 占用 0%。"
             "修复下拉框无法展开：浮层宿主派发点击前先判断了「是否可见」，闭合状态的框被直接"
             "跳过（可见性本来就只该管绘制），现在命中只看命中区；切页时同时清掉旧的闭合框"
             "坐标，避免点到上一页的位置弹出面板。发布流程调整：Actions 不再同步 Gitee——"
             "美国 runner 往 Gitee 传 40MB 单文件会被限速到十几分钟传不完，发行版附件与 "
             "changelog.json 改由本机 packaging/publish-gitee.ps1 上传。",
             "https://gitee.com/kelvinxi/AetherUI/releases/tag/v0.1.7"},
            {"0.1.6", "2026-12-07",
             "新增 CheckBox 复选框（WinUI 3 风格，支持未选 / 勾选 / 不确定三态，勾选时填充强调色"
             "并对勾淡入）；新增整套布局接口（HStack / VStack 权重分配、FlowLayout 自动换行、"
             "Dock 停靠、两栏切分、对齐 / 内边距 / 尺寸约束、响应式断点）；图标页改为流式网格"
             "并按窗口高度铺满，全屏不再留空白；导航栏新增滚动条接口（可开关、可设为滚动时才"
             "显示），底部项固定、上方列表滚动；修复细描边因透明度重复相乘几乎不可见的问题。"
             "修复 deb 在 deepin 25 上提示「依赖关系不满足：libcurl4t64」：Linux 改为运行时加载"
             "系统自带的 libcurl，包依赖只剩 libc6 / libstdc++6 / libgcc-s1；系统没有 libcurl 时"
             "检查更新退回内置日志。"},
            {"0.1.5", "2026-12-06",
             "新增 Canvas 画板控件（绘制 / 颜色 / 粗细接口，橡皮为真擦除）、ColorButton 彩色按钮"
             "（圆形 / 圆角矩形 / 直角矩形）、ProgressBar 加载条控件（确定型 / 不确定型 / 百分比 / "
             "暂停 / 错误态）、NumberBox 数字框（范围钳制 / 步进 / 整数与小数模式 / 基准值）"
             "与 RadioButton 单选控件（选中环由小放大、悬停 / 按下补间）；画板演示页全部由现有控件"
             "拼装。更新日志移到仓库根目录 changelog.json，应用启动时经 Gitee 拉取，"
             "关于页新增「检查更新」比对最新版本。"},
            {"0.1.4", "2026-12-05",
             "新增 Deepin 25 / treeland 原生 Wayland 版：wl_shm 上屏、标题栏拖动与边缘缩放，"
             "并修复该环境下输入框收不到键盘输入；CI 同时产出 Windows / X11 / Wayland 三份独立产物。"},
            {"0.1.3", "2026-12-02",
             "滑块封装为 Slider 控件；exe 内嵌应用图标；修复 X11 任务栏图标闪动。"},
            {"0.1.2", "2026-11-29", "新增滑块控件演示、图标改用 lunasvg 渲染、更新日志。"},
            {"0.1.1", "2026-11-28", "关于页显示系统版本，封装 Label 控件，Windows 单文件 exe 打包。"},
            {"0.1.0", "2026-11-26", "首个 deb 包与 GitHub Actions 打包流程。"},
        },
    };
    return kBuiltin;
}

bool parse_changelog(const std::string& json, Changelog& out) {
    Json root;
    if (!read_json(json, root) || root.type != Json::Type::Object) {
        return false;
    }
    const Json* entries = root.member("entries");
    if (entries == nullptr || entries->type != Json::Type::Array || entries->items.empty()) {
        return false;
    }
    Changelog parsed;
    const Json* latest = root.member("latest");
    if (latest != nullptr && latest->type == Json::Type::String) {
        parsed.latest = latest->text;
    }
    parsed.entries.reserve(entries->items.size());
    for (const Json& item : entries->items) {
        if (item.type != Json::Type::Object) {
            continue;
        }
        const Json* version = item.member("version");
        if (version == nullptr || version->type != Json::Type::String || version->text.empty()) {
            continue;
        }
        ChangelogEntry entry;
        entry.version = version->text;
        const Json* date = item.member("date");
        if (date != nullptr && date->type == Json::Type::String) {
            entry.date = date->text;
        }
        const Json* notes = item.member("notes");
        if (notes != nullptr && notes->type == Json::Type::String) {
            entry.summary = notes->text;
        }
        const Json* download = item.member("download");
        if (download != nullptr && download->type == Json::Type::String) {
            entry.download = download->text;
        }
        parsed.entries.push_back(std::move(entry));
    }
    if (parsed.entries.empty()) {
        return false;
    }
    // 没写 latest 时退回最新一条的版本号。
    if (parsed.latest.empty()) {
        parsed.latest = parsed.entries.front().version;
    }
    out = std::move(parsed);
    return true;
}

ChangelogFeed::ChangelogFeed() : state_(std::make_shared<State>()) {}

ChangelogFeed::~ChangelogFeed() = default;

bool ChangelogFeed::start() {
    if (!http_available()) {
        return false;
    }
    const std::shared_ptr<State> state = state_;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->running) {
            return true;
        }
        state->running = true;
        state->status = Status::Pending;
    }
    // 单开一个线程：启动不等网络，关于页先显示内置条目，拿到远端再换。
    std::thread([state] {
        Changelog found;
        bool ok = false;
        for (const char* source : kSources) {
            const std::string body = http_get(source, kTimeoutMs);
            if (body.empty()) {
                continue;
            }
            if (!parse_changelog(body, found)) {
                // 可能是文件接口的外层包，拆开再解析一次。
                std::string inner;
                if (!unwrap_file_api(body, inner) || !parse_changelog(inner, found)) {
                    continue;
                }
            }
            ok = true;
            break;
        }
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->running = false;
            if (ok) {
                state->data = std::move(found);
                state->status = Status::Ready;
            } else {
                state->status = Status::Failed;
            }
        }
        // 结果到了就要求重绘一帧：主线程在绘制时 poll() 拿结果，
        // 不需要宿主定时轮询（空闲时也能立刻刷新）。
        frame::request();
    }).detach();
    return true;
}

ChangelogFeed::Status ChangelogFeed::poll(Changelog& out) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->status == Status::Ready) {
        out = std::move(state_->data);
        state_->data = Changelog{};
        state_->status = Status::Pending;
        return Status::Ready;
    }
    if (state_->status == Status::Failed) {
        state_->status = Status::Pending;  // 失败只报一次
        return Status::Failed;
    }
    return Status::Pending;
}

}  // namespace aether
