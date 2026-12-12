#include "render/palette.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

static TaskbarTone Solid(uint32_t rgb, std::optional<TaskbarTone> last = {}) {
    return ClassifyTaskbar({rgb, rgb, rgb, rgb, rgb}, last);
}

static uint32_t OpaqueRgb(D2D1_COLOR_F color) {
    assert(color.a == 1.f);
    auto byte = [](float x) { return static_cast<uint32_t>(std::lround(x * 255)); };
    return byte(color.r) << 16 | byte(color.g) << 8 | byte(color.b);
}

static float Contrast(D2D1_COLOR_F ink, uint32_t background, float opacity = 0, bool light = false) {
    float a = TaskbarLuminance(OpaqueRgb(ink)) + 0.05f;
    float b = TaskbarLuminance(background, light ? 1.f : 0.f, opacity) + 0.05f;
    return std::max(a, b) / std::min(a, b);
}

int main() {
    constexpr uint32_t sky = 0xe3eef9, charcoal = 0x202128;
    const auto light = Solid(sky), dark = Solid(charcoal);
    assert(light.light && !light.framelessOpacity && !dark.light && !dark.framelessOpacity);
    assert(Solid(0x346196).framelessOpacity > 0 && Solid(0xb58b61).framelessOpacity > 0);
    assert(ClassifyTaskbar({sky, sky, charcoal, sky, sky}, {}) == light);
    assert(ClassifyTaskbar({sky, charcoal, sky, charcoal, sky}, {}).framelessOpacity > 0);
    assert(Solid(0x7c7c7c, light).light && !Solid(0x7c7c7c, dark).light);
    assert(Solid(sky, dark) == light && Solid(charcoal, light) == dark);

    AppConfig cfg;
    // Two dark taskbars at 125% and 150% used to select different capsule fills.
    const auto first = ClassifyTaskbar({0x373f4f, 0x373f4f, 0x363e4d, 0x353d4c, 0x394050}, {});
    const auto second = ClassifyTaskbar({0x394658, 0x3c485b, 0x364154, 0x303949, 0x2e3647}, {});
    cfg.style = VisualStyle::Minimal;
    assert(ResolveWidgetTheme(cfg, first) == dark && ResolveWidgetTheme(cfg, second) == dark);
    assert(Solid(0x3c485b, Solid(0x777777)).framelessOpacity == 0);
    assert(Contrast(MakeWidgetPalette(second).hot, 0x3c485b) >= 4.5f);

    // Verify the entire gray ramp, including both sides of the transparency cutoff.
    auto prev = Solid(0);
    for (uint32_t gray = 0; gray < 256; ++gray) {
        const auto rgb = gray * 0x010101;
        const auto tone = Solid(rgb, prev);
        const auto pal = MakeWidgetPalette(tone);
        for (auto ink : {pal.labelStrong, pal.label, pal.muted, pal.warn, pal.hot})
            assert(Contrast(ink, rgb, tone.framelessOpacity, tone.light) >= 4.5f);
        if (tone.light == prev.light)
            assert(std::fabs(tone.framelessOpacity - prev.framelessOpacity) <= 2.f / 64);
        prev = tone;
    }

    for (auto mode : {ThemeMode::Auto, ThemeMode::Light, ThemeMode::Dark}) {
        cfg.theme = mode;
        for (auto bg : {light, dark, first, second, Solid(0x346196), Solid(0xb58b61)}) {
            cfg.style = VisualStyle::Minimal;
            assert(ResolveWidgetTheme(cfg, bg) == bg);
            cfg.style = VisualStyle::Capsule;
            const auto capsule = ResolveWidgetTheme(cfg, bg);
            const bool useLight = mode == ThemeMode::Auto ? bg.light : mode == ThemeMode::Light;
            assert(capsule == (useLight ? light : dark));
        }
    }
    for (auto bg : {light, dark}) {
        const auto pal = MakeWidgetPalette(bg);
        for (auto fill : {pal.capsuleBg, pal.capsuleBgHover, pal.capsuleBgPressed}) {
            const auto surface = OpaqueRgb(fill);
            for (auto ink : {pal.labelStrong, pal.label, pal.muted, pal.warn, pal.hot})
                assert(Contrast(ink, surface) >= 4.5f);
        }
        const auto rgb = bg.light ? sky : charcoal;
        for (auto ink : {pal.labelStrong, pal.label, pal.muted, pal.warn, pal.hot})
            assert(Contrast(ink, rgb) >= 4.5f);
        const auto value = AlertColor({0.5f, 0.5f}, pal.labelStrong, pal);
        assert(Contrast(value, rgb) >= 4.5f);
        assert(std::fabs(value.r - (pal.warn.r + pal.hot.r) * 0.5f) < 1e-5f);
    }
    std::puts("PASS: taskbar tone, cross-monitor capsule colors, label and alert contrast");
}
