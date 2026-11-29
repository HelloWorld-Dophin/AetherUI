//! Fluent 图标：SVG 源码 + 按尺寸栅格化的 8 位 alpha 位图缓存。
//!
//! 数据由 `cpp/tools/gen_icons.js` 从 `assets/icons/*.svg` 生成（保留 regular / bold
//! 两套原始 SVG），运行期用 nanosvg 解析后交给自绘光栅，坐标固定为 24×24 视框；
//! 渲染结果按（图标, 像素尺寸, 变体）缓存，之后只做着色叠加。

#pragma once

#include <cstdint>
#include <vector>

#include "gfx/geometry.h"
#include "gfx/painter.h"

namespace aether {

class Painter;

namespace icons {

/// 单个图标的 SVG 源码。
struct IconSource {
    const char* name = nullptr;
    const char* svg = nullptr;
};

extern const IconSource kIconSources[];
extern const int kIconSourceCount;

/// 名称 → 图标下标；找不到返回 -1。
int index_of(const char* name);

/// 下标 → 名称；越界返回空字符串。
const char* name_of(int index);

void draw(Painter& painter, int index, float x, float y, float size, Color color, float scale);

}  // namespace icons
}  // namespace aether
