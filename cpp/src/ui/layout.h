//! 布局工具：堆叠 / 网格 / 换行 / 停靠 / 切分 / 对齐 / 尺寸约束 / 响应式断点。
//! 所有数值都是物理像素，缩放由调用方乘好 s。

#pragma once

#include <algorithm>
#include <vector>

#include "gfx/geometry.h"

namespace aether {

/// 内容页四周内边距（逻辑点）。
constexpr float kContentPadding = 32.0f;
/// 相邻区块之间的间距（逻辑点）。
constexpr float kSectionGap = 16.0f;

/// 主轴尺寸策略：固定 / 占满剩余 / 由内容决定。
enum class Sizing { Fixed, Fill, WrapContent };

/// 交叉轴对齐（Stretch 表示撑满）。
enum class AlignX { Start, Center, End, Stretch };
enum class AlignY { Start, Center, End, Stretch };

/// 一个子项的布局约束（宽高与边距都已乘好 s）。
struct Box {
    float width = 0.0f;
    float height = 0.0f;
    Sizing sizing_x = Sizing::Fixed;
    Sizing sizing_y = Sizing::Fixed;
    /// 主轴剩余空间的分配权重（`Sizing::Fill` 时起作用，<= 0 按 1 算）。
    float weight = 0.0f;
    float min_w = 0.0f;
    float max_w = 0.0f;
    float min_h = 0.0f;
    float max_h = 0.0f;
    /// 四边统一外边距。
    float margin = 0.0f;
    AlignX align_x = AlignX::Stretch;
    AlignY align_y = AlignY::Stretch;
};

/// 尺寸约束：`min_value` / `max_value` 为 0 表示该方向不限制。
inline float constrain(float value, float min_value, float max_value) {
    if (min_value > 0.0f) {
        value = std::max(value, min_value);
    }
    if (max_value > 0.0f) {
        value = std::min(value, max_value);
    }
    return value;
}

/// 在 `area` 里按对齐放一个 `w × h` 的盒子；Stretch 表示沿该方向撑满。
inline Rect align_in(const Rect& area, float w, float h, AlignX ax = AlignX::Stretch,
                     AlignY ay = AlignY::Stretch) {
    const float width = ax == AlignX::Stretch ? area.w : std::min(w, area.w);
    const float height = ay == AlignY::Stretch ? area.h : std::min(h, area.h);
    float x = area.x;
    float y = area.y;
    if (ax == AlignX::Center) {
        x = area.x + (area.w - width) * 0.5f;
    } else if (ax == AlignX::End) {
        x = area.right() - width;
    }
    if (ay == AlignY::Center) {
        y = area.y + (area.h - height) * 0.5f;
    } else if (ay == AlignY::End) {
        y = area.bottom() - height;
    }
    return Rect{x, y, width, height};
}

/// 四边内缩。
inline Rect padding(const Rect& area, float l, float t, float r, float b) {
    return area.inset(l, t, r, b);
}

inline Rect padding(const Rect& area, float all) { return area.inset(all); }

/// 左右两栏（左边固定宽度）。
inline void split_x(const Rect& area, float left_w, float gap, Rect& left, Rect& right) {
    const float w = std::clamp(left_w, 0.0f, area.w);
    left = Rect{area.x, area.y, w, area.h};
    right = Rect{area.x + w + gap, area.y, std::max(area.w - w - gap, 0.0f), area.h};
}

/// 上下两栏（上边固定高度）。
inline void split_y(const Rect& area, float top_h, float gap, Rect& top, Rect& bottom) {
    const float h = std::clamp(top_h, 0.0f, area.h);
    top = Rect{area.x, area.y, area.w, h};
    bottom = Rect{area.x, area.y + h + gap, area.w, std::max(area.h - h - gap, 0.0f)};
}

/// 竖向堆叠：`next` 返回当前区块顶部并推进光标。
struct VStack {
    Rect area;
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float gap = 0.0f;

    void reset(float left, float top, float w, float line_gap) {
        area = Rect{left, top, w, 0.0f};
        x = left;
        y = top;
        width = w;
        gap = line_gap;
    }

    void reset(const Rect& box) {
        area = box;
        x = box.x;
        y = box.y;
        width = box.w;
    }

    float next(float height) {
        const float top = y;
        y += height + gap;
        return top;
    }

    Rect next_rect(float height) {
        const float top = next(height);
        return Rect{x, top, width, height};
    }

    float cursor() const { return y; }
    /// 已用掉的高度（不含末尾间距）。
    float used() const { return std::max(y - area.y - gap, 0.0f); }

    /// 按 Box 的尺寸策略批量排布（主轴纵向，`Fill` 按权重分剩余高度）。
    void arrange(const std::vector<Box>& items, std::vector<Rect>& out) {
        out.clear();
        out.reserve(items.size());
        float used_h = 0.0f;
        float total_weight = 0.0f;
        for (const Box& item : items) {
            used_h += item.margin * 2.0f;
            if (item.sizing_y == Sizing::Fill) {
                total_weight += item.weight > 0.0f ? item.weight : 1.0f;
            } else {
                used_h += constrain(item.height, item.min_h, item.max_h);
            }
        }
        if (!items.empty()) {
            used_h += gap * static_cast<float>(items.size() - 1);
        }
        const float free_h = std::max(area.h - used_h, 0.0f);
        float cursor_y = y;
        for (const Box& item : items) {
            float h = constrain(item.height, item.min_h, item.max_h);
            if (item.sizing_y == Sizing::Fill && total_weight > 0.0f) {
                const float weight = item.weight > 0.0f ? item.weight : 1.0f;
                h = constrain(free_h * weight / total_weight, item.min_h, item.max_h);
            }
            const float w = item.sizing_x == Sizing::Fill ? width - item.margin * 2.0f : item.width;
            const Rect cell{x + item.margin, cursor_y + item.margin, std::max(w, 0.0f), h};
            out.push_back(align_in(cell, cell.w, h, item.align_x, item.align_y));
            cursor_y += item.margin * 2.0f + h + gap;
        }
        y = cursor_y;
    }
};

/// 横向堆叠：`next` 返回当前区块矩形并推进光标。
struct HStack {
    Rect area;
    float x = 0.0f;
    float gap = 0.0f;
    AlignY align = AlignY::Stretch;

    void reset(float left, float top, float w, float h, float line_gap,
               AlignY cross_align = AlignY::Stretch) {
        area = Rect{left, top, w, h};
        x = left;
        gap = line_gap;
        align = cross_align;
    }

    void reset(const Rect& box, float line_gap, AlignY cross_align = AlignY::Stretch) {
        area = box;
        x = box.x;
        gap = line_gap;
        align = cross_align;
    }

    Rect next(float width, float height) { return next(width, height, align); }

    Rect next(float width, float height, AlignY cross_align) {
        const float w = std::max(width, 0.0f);
        const Rect cell{x, area.y, w, area.h};
        const Rect out = align_in(cell, w, height, AlignX::Start, cross_align);
        x += w + gap;
        return out;
    }

    /// 取走剩余的全部宽度（给「占满」的项用）。
    Rect take_rest(float height = 0.0f) { return next(remaining(), height); }

    float remaining() const { return std::max(area.right() - x, 0.0f); }
    float cursor() const { return x; }

    /// 按 Box 的尺寸策略批量排布（主轴横向，`Fill` 按权重分剩余宽度）。
    void arrange(const std::vector<Box>& items, std::vector<Rect>& out) {
        out.clear();
        out.reserve(items.size());
        float used_w = 0.0f;
        float total_weight = 0.0f;
        for (const Box& item : items) {
            used_w += item.margin * 2.0f;
            if (item.sizing_x == Sizing::Fill) {
                total_weight += item.weight > 0.0f ? item.weight : 1.0f;
            } else {
                used_w += constrain(item.width, item.min_w, item.max_w);
            }
        }
        if (!items.empty()) {
            used_w += gap * static_cast<float>(items.size() - 1);
        }
        const float free_w = std::max(area.w - used_w, 0.0f);
        float cursor_x = x;
        for (const Box& item : items) {
            float w = constrain(item.width, item.min_w, item.max_w);
            if (item.sizing_x == Sizing::Fill && total_weight > 0.0f) {
                const float weight = item.weight > 0.0f ? item.weight : 1.0f;
                w = constrain(free_w * weight / total_weight, item.min_w, item.max_w);
            }
            const float h =
                item.sizing_y == Sizing::Fill ? area.h - item.margin * 2.0f
                                              : constrain(item.height, item.min_h, item.max_h);
            const Rect cell{cursor_x + item.margin, area.y + item.margin, std::max(w, 0.0f), h};
            out.push_back(align_in(cell, cell.w, h, AlignX::Start, item.align_y));
            cursor_x += item.margin * 2.0f + w + gap;
        }
        x = cursor_x;
    }
};

/// 等宽列网格：按固定列数换行。
struct Grid {
    float x = 0.0f;
    float y = 0.0f;
    int columns = 1;
    float cell_width = 0.0f;
    float cell_height = 0.0f;
    float gap_x = 0.0f;
    float gap_y = 0.0f;

    void reset(float left, float top, int cols, float cell_w, float cell_h, float gx, float gy) {
        x = left;
        y = top;
        columns = std::max(cols, 1);
        cell_width = cell_w;
        cell_height = cell_h;
        gap_x = gx;
        gap_y = gy;
    }

    Rect cell(int index) const {
        const int col = index % columns;
        const int row = index / columns;
        return Rect{x + static_cast<float>(col) * (cell_width + gap_x),
                    y + static_cast<float>(row) * (cell_height + gap_y), cell_width, cell_height};
    }

    /// 给定行数时的内容总高度。
    float height_for_rows(int rows) const {
        if (rows <= 0) {
            return 0.0f;
        }
        return static_cast<float>(rows) * cell_height + static_cast<float>(rows - 1) * gap_y;
    }
};

/// 流式网格：给定格子的最小宽度，列数随可用宽度自适应。
struct FlowLayout {
    Rect rect;
    float min_cell_width = 200.0f;
    float cell_height = 88.0f;
    float gap_x = 8.0f;
    float gap_y = 12.0f;

    void reset(const Rect& area, float min_width, float height, float gx, float gy) {
        rect = area;
        min_cell_width = std::max(min_width, 1.0f);
        cell_height = height;
        gap_x = gx;
        gap_y = gy;
    }

    /// 当前宽度能排几列（至少一列）。
    int columns() const {
        return std::max(1, static_cast<int>((rect.w + gap_x) / (min_cell_width + gap_x)));
    }

    int rows(int count) const {
        return count <= 0 ? 0 : (count + columns() - 1) / columns();
    }

    float cell_width() const {
        const float cols = static_cast<float>(columns());
        return std::max((rect.w - gap_x * (cols - 1.0f)) / cols, 0.0f);
    }

    Rect cell(int index) const {
        const int cols = columns();
        const float w = cell_width();
        const int col = index % cols;
        const int row = index / cols;
        return Rect{rect.x + static_cast<float>(col) * (w + gap_x),
                    rect.y + static_cast<float>(row) * (cell_height + gap_y), w, cell_height};
    }

    /// 内容总高度（喂给 ScrollView）。
    float content_height(int count) const {
        const int r = rows(count);
        return r <= 0 ? 0.0f : static_cast<float>(r) * (cell_height + gap_y) - gap_y;
    }
};

/// 停靠：按上 / 下 / 左 / 右依次扣掉边缘，剩下的给内容。
struct Dock {
    Rect area;

    void reset(const Rect& box) { area = box; }

    Rect top(float h) {
        const float height = std::clamp(h, 0.0f, area.h);
        const Rect out{area.x, area.y, area.w, height};
        area.y += height;
        area.h -= height;
        return out;
    }

    Rect bottom(float h) {
        const float height = std::clamp(h, 0.0f, area.h);
        const Rect out{area.x, area.bottom() - height, area.w, height};
        area.h -= height;
        return out;
    }

    Rect left(float w) {
        const float width = std::clamp(w, 0.0f, area.w);
        const Rect out{area.x, area.y, width, area.h};
        area.x += width;
        area.w -= width;
        return out;
    }

    Rect right(float w) {
        const float width = std::clamp(w, 0.0f, area.w);
        const Rect out{area.right() - width, area.y, width, area.h};
        area.w -= width;
        return out;
    }

    Rect fill() const { return area; }
};

/// 响应式断点（逻辑点，与缩放 s 无关；判断时传 window_w / s）。
enum class Breakpoint { Compact, Medium, Wide };

inline Breakpoint breakpoint_for(float width) {
    if (width < 600.0f) {
        return Breakpoint::Compact;
    }
    return width < 900.0f ? Breakpoint::Medium : Breakpoint::Wide;
}

/// 窄屏（Compact）时该改成纵向排列。
inline bool stack_vertically(float width) { return breakpoint_for(width) == Breakpoint::Compact; }

}  // namespace aether
