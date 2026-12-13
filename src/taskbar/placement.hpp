#pragma once

#include "taskbar/widget_layout.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

struct HorizontalSpan {
    int left;
    int right;
};

struct TaskbarSlot {
    int x;
    int width;
    HorizontalSpan freeSpan;
    WidgetLayout layout;
};

// Scan the gaps once. Prefer more information, then the nearest right edge
// to the user's selection. Round each width exactly as it will be drawn.
inline std::optional<TaskbarSlot> FindTaskbarSlot(
    int left, int right, int preferredRight, int gap, std::vector<HorizontalSpan> occupied,
    std::span<const WidgetLayout> layouts, VisualStyle style, float scale) {
    std::sort(occupied.begin(), occupied.end(), [](const auto& a, const auto& b) {
        return a.left < b.left;
    });

    std::optional<TaskbarSlot> best;
    int64_t bestDistance = INT64_MAX;
    auto consider = [&](int begin, int end) {
        if (end <= begin || (best && end - begin < best->width)) return;
        for (const auto& layout : layouts) {
            const int width = static_cast<int>(std::lround(layout.Width(style) * scale));
            if (width > end - begin || width <= 0) continue;
            const int edge = std::clamp(preferredRight, begin + width, end);
            const auto distance = std::abs(static_cast<int64_t>(edge) - preferredRight);
            if (!best || width > best->width || (width == best->width && distance < bestDistance)) {
                best = TaskbarSlot{edge - width, width, {begin, end}, layout};
                bestDistance = distance;
            }
            break;
        }
    };

    int cursor = left;
    for (const auto& span : occupied) {
        if (span.right <= span.left) continue;
        int begin = std::max(left, span.left - gap);
        int end = std::min(right, span.right + gap);
        if (end <= cursor || begin >= right) continue;
        consider(cursor, begin);
        cursor = std::max(cursor, end);
    }
    consider(cursor, right);
    return best;
}
