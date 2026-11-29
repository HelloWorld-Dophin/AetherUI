//! 打包进可执行文件的资源（Windows 单文件 exe）。
//!
//! CMake 选项 `AETHERUI_BUNDLE_ASSETS=ON` 时，字体等资源以 RCDATA 形式编译进
//! exe，运行期不需要旁边的 assets 目录；其他平台该接口恒返回 false。

#pragma once

#include <cstddef>

namespace aether {

struct EmbeddedAsset {
    const void* data = nullptr;
    size_t size = 0;
};

/// 按文件名取内置资源（如 "SarasaUiSC-Regular.ttf"）；找不到返回 false。
bool embedded_asset(const char* name, EmbeddedAsset& out);

}  // namespace aether
