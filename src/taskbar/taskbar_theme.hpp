#pragma once

#include "core/config.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

struct TaskbarTone {
    bool light;
    bool reinforce; // Midtones, mixed backgrounds, or a capsule over the opposite theme.
    bool operator==(const TaskbarTone&) const = default;
};

// Sampled only when the taskbar background is checked, never during painting.
inline float TaskbarLuminance(uint32_t rgb) {
    auto linear = [](uint32_t byte) {
        const float s = (byte & 255) / 255.f;
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * linear(rgb >> 16) + 0.7152f * linear(rgb >> 8) + 0.0722f * linear(rgb);
}

inline TaskbarTone ClassifyTaskbar(const std::array<uint32_t, 5>& samples,
                                   std::optional<TaskbarTone> previous) {
    std::array<float, 5> values;
    std::transform(samples.begin(), samples.end(), values.begin(), TaskbarLuminance);
    std::sort(values.begin(), values.end());
    // Choose ink by median luminance. Ignore one outlier at either edge when
    // checking if labels need a backing. Keep both decisions stable near a threshold.
    const float threshold = !previous ? 0.20f : (previous->light ? 0.16f : 0.24f);
    const bool light = values[2] >= threshold;
    const bool reinforced = previous && previous->reinforce;
    const bool mixed = light ? values[1] < (reinforced ? 0.64f : 0.57f)
                             : values[3] > (reinforced ? 0.043f : 0.058f);
    return {light, mixed};
}

inline TaskbarTone ResolveWidgetTheme(const AppConfig& cfg, TaskbarTone background) {
    if (cfg.style == VisualStyle::Minimal || cfg.theme == ThemeMode::Auto) return background;
    const bool light = cfg.theme == ThemeMode::Light;
    return {light, background.reinforce || light != background.light};
}
