#include "render/palette.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

static TaskbarTone Solid(uint32_t rgb, std::optional<TaskbarTone> last = {}) {
    return ClassifyTaskbar({rgb, rgb, rgb, rgb, rgb}, last);
}

static float Contrast(D2D1_COLOR_F ink, uint32_t background) {
    assert(ink.a == 1.f);
    auto byte = [](float x) { return static_cast<uint32_t>(std::lround(x * 255)); };
    const auto rgb = byte(ink.r) << 16 | byte(ink.g) << 8 | byte(ink.b);
    float a = TaskbarLuminance(rgb) + 0.05f, b = TaskbarLuminance(background) + 0.05f;
    return std::max(a, b) / std::min(a, b);
}

int main() {
    constexpr uint32_t sky = 0xe3eef9, charcoal = 0x202128;
    const auto light = Solid(sky), dark = Solid(charcoal);
    assert(light.light && !light.reinforce && !dark.light && !dark.reinforce);
    assert(Solid(0x346196).reinforce && Solid(0xb58b61).reinforce);
    assert(ClassifyTaskbar({sky, sky, charcoal, sky, sky}, {}) == light);
    assert(ClassifyTaskbar({sky, charcoal, sky, charcoal, sky}, {}).reinforce);
    assert(Solid(0x7c7c7c, light).light && !Solid(0x7c7c7c, dark).light);
    assert(Solid(sky, dark) == light && Solid(charcoal, light) == dark);

    AppConfig cfg;
    for (auto bg : {light, dark}) {
        for (auto mode : {ThemeMode::Auto, ThemeMode::Light, ThemeMode::Dark}) {
            cfg.theme = mode;
            cfg.style = VisualStyle::Minimal;
            assert(ResolveWidgetTheme(cfg, bg) == bg);
            cfg.style = VisualStyle::Capsule;
            const auto capsule = ResolveWidgetTheme(cfg, bg);
            const bool manual = mode != ThemeMode::Auto;
            assert(capsule.light == (manual ? mode == ThemeMode::Light : bg.light));
            assert(capsule.reinforce == (capsule.light != bg.light));
            if (capsule.reinforce) assert(MakeWidgetPalette(capsule).capsuleBg.a >= 0.9f);
        }
        const auto pal = MakeWidgetPalette(bg);
        const auto rgb = bg.light ? sky : charcoal;
        for (auto ink : {pal.labelStrong, pal.label, pal.muted, pal.warn, pal.hot})
            assert(Contrast(ink, rgb) >= 4.5f);
        const auto value = AlertColor({0.5f, 0.5f}, pal.labelStrong, pal);
        assert(Contrast(value, rgb) >= 4.5f);
        assert(std::fabs(value.r - (pal.warn.r + pal.hot.r) * 0.5f) < 1e-5f);
    }
    std::puts("PASS: taskbar tone, stability, opposite themes, label and alert contrast");
}
