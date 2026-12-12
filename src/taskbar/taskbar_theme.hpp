#pragma once

#include "core/config.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

struct TaskbarTone {
    bool light;
    bool reinforceCapsule;
    float framelessOpacity = 0;
    bool operator==(const TaskbarTone&) const = default;
};

// Lowest-contrast text in each taskbar palette, including load alerts.
inline constexpr uint32_t kLightWidgetWarn = 0x8f4b05;
inline constexpr uint32_t kDarkWidgetHot = 0xffa5a5;

// Sampled only when the taskbar background is checked, never during painting.
inline float TaskbarLuminance(uint32_t rgb, float backing = 0, float opacity = 0) {
    auto linear = [=](uint32_t byte) {
        const float s = std::lerp((byte & 255) / 255.f, backing, opacity);
        return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * linear(rgb >> 16) + 0.7152f * linear(rgb >> 8) + 0.0722f * linear(rgb);
}

inline float FramelessOpacity(bool light, float luminance, uint32_t rgb) {
    // Keep the taskbar transparent whenever even the weakest ink has 4.5:1 contrast.
    static const float minLight = (TaskbarLuminance(kLightWidgetWarn) + 0.05f) * 4.5f - 0.05f;
    static const float maxDark = (TaskbarLuminance(kDarkWidgetHot) + 0.05f) / 4.5f - 0.05f;
    auto readable = [light](float value) { return light ? value >= minLight : value <= maxDark; };
    if (readable(luminance)) return 0;

    // Blend in sRGB as in the renderer. Six steps find the minimum opacity
    // to within 1/64 and avoid repainting for tiny sample fluctuations.
    float lo = 0, hi = 1;
    for (int i = 0; i < 6; ++i) {
        const float mid = (lo + hi) * 0.5f;
        if (readable(TaskbarLuminance(rgb, light ? 1.f : 0.f, mid))) hi = mid;
        else lo = mid;
    }
    return hi;
}

inline TaskbarTone ClassifyTaskbar(const std::array<uint32_t, 5>& samples,
                                   std::optional<TaskbarTone> previous) {
    std::array<std::pair<float, uint32_t>, 5> values;
    for (size_t i = 0; i < samples.size(); ++i) {
        values[i] = {TaskbarLuminance(samples[i]), samples[i]};
    }
    std::sort(values.begin(), values.end());
    // Choose ink by median luminance and ignore one extreme sample at each end.
    const float threshold = !previous ? 0.20f : (previous->light ? 0.16f : 0.24f);
    const bool light = values[2].first >= threshold;
    const auto [luminance, rgb] = values[light ? 1 : 3];
    const bool reinforced = previous && previous->reinforceCapsule;
    const bool capsule = light ? luminance < (reinforced ? 0.64f : 0.57f)
                               : luminance > (reinforced ? 0.043f : 0.058f);
    return {light, capsule, FramelessOpacity(light, luminance, rgb)};
}

inline TaskbarTone ResolveWidgetTheme(const AppConfig& cfg, TaskbarTone background) {
    if (cfg.style == VisualStyle::Minimal) return {background.light, false, background.framelessOpacity};
    const bool light = cfg.theme == ThemeMode::Auto ? background.light : cfg.theme == ThemeMode::Light;
    return {light, background.reinforceCapsule || light != background.light};
}
