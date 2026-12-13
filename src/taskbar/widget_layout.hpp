#pragma once

#include "core/config.hpp"
#include <span>

// Coordinates exclude the capsule's outer padding. A zero start hides that
// column. The CPU column always starts at 8 and shares its rows with RAM
// when there is no separate memory column.
struct WidgetLayout {
    float widthDip;
    float gpuX = 0;
    float memoryX = 0;
    float networkX = 0;
    float goldX = 0;
    float heightDip = 40;

    static constexpr float Padding(VisualStyle style) {
        return style == VisualStyle::Capsule ? 4.0f : 0.0f;
    }
    constexpr float Width(VisualStyle style) const {
        return widthDip + 2 * Padding(style);
    }
    constexpr bool ShowsBars(const AppConfig& cfg) const {
        return cfg.showMiniBars && heightDip >= 36.0f;
    }
};

// Try the richest layout first, on each taskbar independently.
inline constexpr WidgetLayout kWidgetLayouts[] = {
    // width  GPU   memory  network  gold
    { 426,    87,   160,    274,     349 },
    { 344,    87,   160,    274          },
    { 304,    87,   160,    234          }, // percentages only
    { 230,    87,     0,    160          },
    { 157,     0,     0,     87          },
    {  82                                },
};

inline constexpr std::span<const WidgetLayout> WidgetLayouts(bool showGoldPrice) {
    return std::span<const WidgetLayout>(kWidgetLayouts).subspan(showGoldPrice ? 0 : 1);
}
