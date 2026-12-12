#pragma once

#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d2d1_1.h>
#include "collectors/sensors.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace anim {

// Frame-rate independent exponential smoothing. Returns true while still moving.
inline bool Damp(float& current, float target, float speed, float dt, float eps = 0.002f) {
    float diff = target - current;
    if (std::fabs(diff) <= eps) {
        if (current != target) {
            current = target;
            return true;
        }
        return false;
    }
    float factor = 1.0f - std::exp(-speed * dt);
    current += diff * factor;
    if (std::fabs(target - current) <= eps) {
        current = target;
    }
    return true;
}

inline bool DampDouble(double& current, double target, float speed, float dt, double eps = 0.05) {
    double diff = target - current;
    if (std::fabs(diff) <= eps) {
        if (current != target) {
            current = target;
            return true;
        }
        return false;
    }
    double factor = 1.0 - std::exp(-static_cast<double>(speed) * static_cast<double>(dt));
    current += diff * factor;
    if (std::fabs(target - current) <= eps) {
        current = target;
    }
    return true;
}

inline constexpr int kCpuSegments = 10;
inline constexpr int kGpuSegments = 9;
inline constexpr int kSplitGpuSegments = 5;
inline constexpr int kMemorySegments = 7;
inline constexpr int kOverviewSegments = 24;

// The first segment is fully lit even at low nonzero loads. Use the same
// fill rule for drawing and scheduling so identical bars need no frames.
inline float MeterFill(double pct, int segments) {
    const float fill = static_cast<float>(std::clamp(pct / 100.0, 0.0, 1.0) * segments);
    return pct > 0.1 ? std::max(1.0f, fill) : fill;
}

inline bool DampMeter(double& current, double target, float dt, int segments) {
    if (segments <= 0 || MeterFill(current, segments) == MeterFill(target, segments)) {
        current = target;
        return false;
    }
    return DampDouble(current, target, 16.0f, dt, 0.08);
}

inline D2D1_COLOR_F LerpColor(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    float k = std::clamp(t, 0.0f, 1.0f);
    return D2D1::ColorF(
        a.r + (b.r - a.r) * k,
        a.g + (b.g - a.g) * k,
        a.b + (b.b - a.b) * k,
        a.a + (b.a - a.a) * k);
}

} // namespace anim

struct PopupMotionSpec {
    float fromOpacity = 0.0f;
    float toOpacity = 1.0f;
    float fromOffsetXDip = 0.0f;
    float toOffsetXDip = 0.0f;
    float fromOffsetYDip = 0.0f;
    float toOffsetYDip = 0.0f;
    float fromScale = 1.0f;
    float toScale = 1.0f;
    float centerXRatio = 0.5f;
    float centerYRatio = 0.5f;
    float durationSec = 0.16f;
    bool easeOut = true;
};

// Animate the strength of each alert, not RGB. Each taskbar and the flyout
// can then apply the same transition to a different palette.
struct AlertMix {
    float warn = 0, hot = 0;

    static AlertMix Load(double pct, bool memory = false) {
        if (pct >= (memory ? 90 : 88)) return {0, 1};
        if (pct >= (memory ? 78 : 70)) return {1, 0};
        return {};
    }

    static AlertMix Temperature(double temp) {
        if (temp >= 80) return {0, 1};
        if (temp >= 66) return {1, 0};
        return {};
    }

    bool Step(AlertMix target, float dt) {
        bool moving = anim::Damp(warn, target.warn, 18.f, dt, 0.004f);
        moving |= anim::Damp(hot, target.hot, 18.f, dt, 0.004f);
        return moving;
    }
};

struct MetricAlerts {
    AlertMix cpu, gpu, vram, ram, cpuTemp, gpuTemp;

    static MetricAlerts From(const SystemSnapshot& s) {
        return {AlertMix::Load(s.cpuPercent),
                AlertMix::Load(s.gpu.hasUsage ? s.gpu.percent : 0),
                AlertMix::Load(s.gpu.hasVram ? s.gpu.vramPercent : 0, true),
                AlertMix::Load(s.ramPercent, true),
                AlertMix::Temperature(s.hasCpuTemp ? s.cpuTempC : 0),
                AlertMix::Temperature(s.gpu.hasTemp ? s.gpu.tempC : 0)};
    }
};

struct AnimatedMetrics {
    bool initialized = false;

    double cpuPct = 0.0;
    double gpuPct = 0.0;
    double igpuPct = 0.0;
    double vramPct = 0.0;
    double ramPct = 0.0;

    // Smoothly damped chart vertical ceilings to avoid vertical snap on spikes
    double cpuSparkCeil = 20.0;
    double gpuSparkCeil = 20.0;
    double netFlyoutMax = 10240.0;

    // 1.0 right after a new sample arrives -> smoothly settles to 0.0 (horizontal glide)
    float historySlide = 0.0f;

    MetricAlerts alerts{};
};

enum class FlyoutControl : int {
    None = -1,
    GearBtn = 0,
    BackBtn = 1,
    SegStyleMinimal = 2,
    SegStyleCapsule = 3,
    SegThemeAuto = 4,
    SegThemeLight = 5,
    SegThemeDark = 6,
    SegRate500 = 7,
    SegRate1000 = 8,
    SegRate2000 = 9,
    SegRow2Temp = 10,
    SegRow2Freq = 11,
    SegRow2Mem = 12,
    SegRow2Hide = 13,
    SegDisp0 = 14,
    SegDisp1 = 15,
    SegDisp2 = 16,
    SegDisp3 = 17,
    ToggleMiniBars = 18,
    SegGpuTemp = 19,
    ToggleGold = 20,
    ToggleAutoStart = 21,
    BtnResetPos = 22,
    BtnExit = 23,
    SheetCloseBtn = 24,
    SegGpuIntegrated = 25,
    SegGpuHide = 26,
    Count = 27,
};

struct FlyoutHitMap {
    RECT controls[static_cast<int>(FlyoutControl::Count)]{};
    RECT overviewRows[5]{}; // CPU, GPU, Mem, Net, optional integrated GPU
    RECT sheetCard{};
    RECT sheetListViewport{};
    std::vector<RECT> sheetItemRects;
    float sheetMaxScrollDip = 0.0f;
};

struct FlyoutAnimState {
    // 0.0 = Overview page, 1.0 = Settings page
    float settingsSlide = 0.0f;

    // 0.0 = closed, 1.0 = bottom display picker sheet open (4+ monitors)
    float sheetOpen = 0.0f;
    float sheetScrollY = 0.0f;

    // Smooth hover wash for B1 overview rows (CPU, GPU, Mem, Net)
    float rowHover[5]{};

    // Smooth hover & press for interactive buttons/pills
    float ctrlHover[static_cast<int>(FlyoutControl::Count)]{};
    float ctrlPress[static_cast<int>(FlyoutControl::Count)]{};

    // Smooth toggle switch thumb glide (MiniBars, Gold, AutoStart)
    float togglePos[3]{};
    bool togglesInitialized = false;
};

struct MenuAnimState {
    float pillY = 0.0f;
    float pillAlpha = 0.0f;
    float pillDanger = 0.0f;
    bool hasPillPos = false;
};
