#include "ui/app_identity.h"

#include "platform/paths.h"

namespace aether {
namespace {

struct State {
    std::string title;
    AppIcon icon;
    unsigned version = 1;
};

State& state() {
    static State instance;
    return instance;
}

}  // namespace

void AppIdentity::set_title(const char* title) {
    State& s = state();
    s.title = title != nullptr ? title : "";
    ++s.version;
}

const std::string& AppIdentity::title() { return state().title; }

bool AppIdentity::set_icon(const char* icon) {
    const std::string source = icon != nullptr ? icon : "";
    std::string resolved = find_asset(source);
    if (resolved.empty()) {
        resolved = find_asset("icons/" + source);
    }
    AppIcon parsed(resolved.empty() ? source : resolved);
    if (!parsed.valid()) {
        return false;
    }
    State& s = state();
    s.icon = parsed;
    ++s.version;
    return true;
}

const AppIcon& AppIdentity::icon() { return state().icon; }

unsigned AppIdentity::version() { return state().version; }

}  // namespace aether
