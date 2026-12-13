#include "render/render_engine.hpp"
#include "render/palette.hpp"
#include "render/draw_primitives.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

void RenderEngine::DrawWidgetContent(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brMain,
    ID2D1SolidColorBrush* brAux,
    const WidgetDimensions& dim,
    const AppConfig& cfg,
    const SystemSnapshot& snap,
    const WidgetLayout& layout,
    const GoldQuote& gold,
    const AnimatedMetrics& anim,
    float hoverProgress,
    float pressProgress,
    TaskbarTone theme,
    bool barsOnly) {
    const bool light = theme.light;
    const bool capsule = (cfg.style == VisualStyle::Capsule);
    const Palette pal = MakeWidgetPalette(theme);
    const auto alerts = anim.initialized ? anim.alerts : MetricAlerts::From(snap);
    const bool showBars = layout.ShowsBars(cfg);
    const float pad = WidgetLayout::Padding(cfg.style);

    const float hoverT = std::clamp(hoverProgress, 0.0f, 1.0f);
    const float pressT = std::clamp(pressProgress, 0.0f, 1.0f);

    if (capsule) {
        D2D1_COLOR_F bgCol = anim::LerpColor(pal.capsuleBg, pal.capsuleBgHover, hoverT);
        bgCol = anim::LerpColor(bgCol, pal.capsuleBgPressed, pressT);

        D2D1_COLOR_F borderHover = light ? Rgba(20, 20, 24, 0.14f) : Rgba(255, 255, 255, 0.18f);
        D2D1_COLOR_F borderCol = anim::LerpColor(pal.capsuleBorder, borderHover, std::max(hoverT, pressT));

        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, dim.widthDip - 0.5f, dim.heightDip - 0.5f), 8.5f, 8.5f);
        brMain->SetColor(bgCol);
        rt->FillRoundedRectangle(&rr, brMain);
        brMain->SetColor(borderCol);
        rt->DrawRoundedRectangle(&rr, brMain, 1.0f);

        // Subtle top glass bevel
        brMain->SetColor(pal.capsuleHighlight);
        rt->DrawLine(D2D1::Point2F(10.0f, 1.5f), D2D1::Point2F(dim.widthDip - 10.0f, 1.5f), brMain, 1.0f);
    } else {
        const auto rr = D2D1::RoundedRect(
            D2D1::RectF(0.5f, 1.0f, dim.widthDip - 0.5f, dim.heightDip - 1.0f), 7.5f, 7.5f);
        if (theme.framelessOpacity > 0) {
            brMain->SetColor(D2D1::ColorF(light ? 0xffffffu : 0x000000u, theme.framelessOpacity));
            rt->FillRoundedRectangle(rr, brMain);
        }
        float pillT = std::max(hoverT, pressT);
        if (pillT > 0.005f) {
            // Smooth Fluent hover/press wash during pointer interaction
            D2D1_COLOR_F hoverBg = light ? Rgba(255, 255, 255, 0.64f) : Rgba(255, 255, 255, 0.072f);
            D2D1_COLOR_F pressBg = light ? Rgba(255, 255, 255, 0.82f) : Rgba(255, 255, 255, 0.115f);
            D2D1_COLOR_F hc = anim::LerpColor(hoverBg, pressBg, pressT);
            hc.a *= pillT;

            D2D1_COLOR_F bc = light ? Rgba(20, 20, 24, 0.068f) : Rgba(255, 255, 255, 0.09f);
            bc.a *= pillT;

            brMain->SetColor(hc);
            rt->FillRoundedRectangle(&rr, brMain);
            brMain->SetColor(bc);
            rt->DrawRoundedRectangle(&rr, brMain, 1.0f);
        }
    }

    struct ColBox { float x; float w; };
    const ColBox cpu{pad + 8.0f, 65.0f};
    const ColBox gpu{pad + layout.gpuX, 59.0f};
    const ColBox memory{pad + layout.memoryX, layout.networkX - layout.memoryX - 14.0f};
    const bool summary = !layout.memoryX;
    const auto mode = cfg.EffectiveGpuRow(snap.HasDualGpu());
    const auto cpuSigCol = AlertColor(alerts.cpu, pal.accentCpu, pal);
    const auto gpuSigCol = AlertColor(alerts.gpu, pal.accentGpu, pal);

    // A partial frame needs the background and the meters, but no text,
    // number formatting, icons or separators. The surface clips the strip.
    if (showBars) {
        const float barH = 2.6f;
        const float y = dim.heightDip - barH - (capsule ? 3.2f : 2.6f);
        auto meter = [&](ColBox c, double value, int segments, D2D1_COLOR_F color) {
            DrawSegmentedMeter(rt, c.x, y, c.w, barH, value, segments, pal.trackBg, color,
                brMain, segments == anim::kSplitSegments ? 1.5f : 1.6f);
        };
        auto pair = [&](ColBox c, double a, D2D1_COLOR_F ca, double b, D2D1_COLOR_F cb, int segments) {
            const float gap = segments == anim::kSplitSegments ? 5.0f : 6.0f;
            const float half = (c.w - gap) * 0.5f;
            meter({c.x, half}, a, segments, ca);
            meter({c.x + half + gap, half}, b, segments, cb);
        };
        // Whole-number readouts should clear immediately at zero.
        auto whole = [&](bool valid, double value, double animated) {
            return valid && std::nearbyint(value) > 0 ? (anim.initialized ? animated : value) : 0.0;
        };
        const double cpuPct = anim.initialized ? anim.cpuPct : snap.cpuPercent;
        const double ramPct = anim.initialized ? anim.ramPct : snap.ramPercent;
        const auto ramColor = AlertColor(alerts.ram, pal.accentRam, pal);
        if (summary) {
            pair(cpu, cpuPct, cpuSigCol, ramPct, ramColor, anim::kSplitSegments);
        } else {
            meter(cpu, cpuPct, anim::kCpuSegments, cpuSigCol);
            const double vram = whole(snap.gpu.hasVram, snap.gpu.vramPercent, anim.vramPct);
            const auto color = snap.gpu.hasVram ? AlertColor(alerts.vram, pal.accentVram, pal) : pal.muted;
            pair(memory, vram, color, ramPct, ramColor, anim::kMemorySegments);
        }
        if (layout.gpuX) {
            const double pct = whole(snap.gpu.hasUsage, snap.gpu.percent, anim.gpuPct);
            if (mode == GpuRowMode::Integrated) {
                const double igpu = whole(snap.igpu.hasUsage, snap.igpu.percent, anim.igpuPct);
                const auto color = AlertColor(AlertMix::Load(snap.igpu.percent), pal.accentCpu, pal);
                pair(gpu, pct, gpuSigCol, igpu, color, anim::kSplitSegments);
            } else {
                meter(gpu, pct, anim::kGpuSegments, gpuSigCol);
            }
        }
    }
    if (barsOnly) return;

    IDWriteTextFormat* fmtLabel = capsule ? m_fmtLabel : m_fmtMinLabel;
    IDWriteTextFormat* fmtValue = capsule ? m_fmtValue : m_fmtMinValue;
    IDWriteTextFormat* fmtSubVal = m_fmtMinSubVal;
    brMain->SetColor(pal.divider);
    for (float x : {layout.gpuX, layout.memoryX, layout.networkX, layout.goldX}) {
        if (!x) continue;
        const float dx = pad + x - 7.5f;
        rt->DrawLine(D2D1::Point2F(dx, 9.0f), D2D1::Point2F(dx, dim.heightDip - 9.0f), brMain, 1.0f);
    }

    const float rowH = 14.0f;
    const float shrink = (40.0f - dim.heightDip) * 0.5f;
    const float yRow1 = std::max(0.0f, (showBars ? 3.0f : 5.0f) - shrink);
    const float yRow2 = std::min(dim.heightDip - rowH, (showBars ? 17.5f : 20.5f) - shrink);
    const float yCenter = (dim.heightDip - rowH) * 0.5f;
    const float singleRowY = showBars ? yCenter - 3.0f : yCenter;

    wchar_t valBuf[48]{};

    // CPU, paired with RAM in the smallest layouts.
    {
        const auto& c = cpu;
        D2D1_COLOR_F cpuCol = AlertColor(alerts.cpu, pal.labelStrong, pal);
        const auto row = summary ? Row2Col1Mode::MemPct : cfg.EffectiveCpuRow(snap.hasCpuTemp, snap.hasCpuFreq);
        const float r1y = row == Row2Col1Mode::Hide ? singleRowY : yRow1;
        if (summary) {
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, L"CPU", fmtLabel, D2D1::RectF(c.x, r1y, c.x + 23, r1y + rowH), brAux, false);
        } else {
            brMain->SetColor(cpuSigCol);
            DrawCpuIcon(rt, m_roundStroke, c.x + 5.5f, r1y + rowH * 0.5f, brMain, 0.84f);
        }

        _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.1f%%", snap.cpuPercent);
        brMain->SetColor(cpuCol);
        DrawTextFormatted(rt, valBuf, fmtValue, D2D1::RectF(c.x + 13.0f, r1y, c.x + c.w, r1y + rowH), brMain, true);

        brAux->SetColor(pal.muted);
        if (row == Row2Col1Mode::CpuFreq) {
            DrawTextFormatted(rt, L"CPU", fmtLabel, D2D1::RectF(c.x, yRow2, c.x + 28.0f, yRow2 + rowH), brAux, false);
            if (snap.hasCpuFreq) {
                _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.2f GHz", snap.cpuFreqGhz);
            } else {
                wcscpy_s(valBuf, L"--");
            }
            brMain->SetColor(pal.label);
            DrawTextFormatted(rt, valBuf, fmtSubVal, D2D1::RectF(c.x + 24.0f, yRow2, c.x + c.w, yRow2 + rowH), brMain, true);
        } else if (row == Row2Col1Mode::CpuTemp) {
            DrawTextFormatted(rt, L"CPU", fmtLabel, D2D1::RectF(c.x, yRow2, c.x + 28.0f, yRow2 + rowH), brAux, false);
            if (snap.hasCpuTemp) {
                _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.0f°C", snap.cpuTempC);
            } else {
                wcscpy_s(valBuf, L"--");
            }
            D2D1_COLOR_F tempCol = snap.hasCpuTemp
                ? AlertColor(alerts.cpuTemp, pal.label, pal)
                : pal.label;
            brMain->SetColor(tempCol);
            DrawTextFormatted(rt, valBuf, fmtSubVal, D2D1::RectF(c.x + 24.0f, yRow2, c.x + c.w, yRow2 + rowH), brMain, true);
        } else if (row == Row2Col1Mode::MemPct) {
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, L"内存", fmtLabel, D2D1::RectF(c.x, yRow2, c.x + 23, yRow2 + rowH), brAux, false);
            _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, summary ? L"%.0f%%" : L"%.1f%%", snap.ramPercent);
            brMain->SetColor(AlertColor(alerts.ram, pal.labelStrong, pal));
            DrawTextFormatted(rt, valBuf, summary ? fmtValue : fmtSubVal, D2D1::RectF(c.x + 24.0f, yRow2, c.x + c.w, yRow2 + rowH), brMain, true);
        }
    }

    // GPU
    if (layout.gpuX) {
        const auto& c = gpu;
        D2D1_COLOR_F gpuCol = AlertColor(alerts.gpu, pal.labelStrong, pal);
        const bool hasTemp = mode == GpuRowMode::Temperature && snap.gpu.hasTemp;
        float r1y = hasTemp ? yRow1 : singleRowY;

        if (mode == GpuRowMode::Integrated) {
            auto drawCard = [&](float y, const wchar_t* label, const GpuMetrics& card, D2D1_COLOR_F color) {
                brAux->SetColor(pal.label);
                DrawTextFormatted(rt, label, fmtLabel, D2D1::RectF(c.x, y, c.x + 23, y + rowH), brAux, false);
                if (card.hasUsage) _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.0f%%", card.percent);
                else wcscpy_s(valBuf, L"--");
                brMain->SetColor(card.hasUsage ? color : pal.muted);
                DrawTextFormatted(rt, valBuf, fmtValue, D2D1::RectF(c.x + 23, y, c.x + c.w, y + rowH), brMain, true);
            };
            drawCard(yRow1, L"独显", snap.gpu, gpuCol);
            drawCard(yRow2, L"核显", snap.igpu, AlertColor(AlertMix::Load(snap.igpu.percent), pal.labelStrong, pal));
        } else {
            brMain->SetColor(snap.gpu.hasUsage ? gpuSigCol : pal.muted);
            DrawGpuIcon(rt, m_roundStroke, c.x + 5.5f, r1y + rowH * 0.5f, brMain, 0.86f);

            if (snap.gpu.hasUsage) {
                _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.0f%%", snap.gpu.percent);
            } else {
                wcscpy_s(valBuf, L"--");
            }
            brMain->SetColor(gpuCol);
            DrawTextFormatted(rt, valBuf, fmtValue, D2D1::RectF(c.x + 13.0f, r1y, c.x + c.w, r1y + rowH), brMain, true);

            if (hasTemp) {
                brAux->SetColor(pal.muted);
                DrawTextFormatted(rt, L"GPU", fmtLabel, D2D1::RectF(c.x, yRow2, c.x + 28.0f, yRow2 + rowH), brAux, false);
                _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.0f°C", snap.gpu.tempC);
                brMain->SetColor(AlertColor(alerts.gpuTemp, pal.label, pal));
                DrawTextFormatted(rt, valBuf, fmtSubVal, D2D1::RectF(c.x + 24.0f, yRow2, c.x + c.w, yRow2 + rowH), brMain, true);
            }
        }
    }

    // VRAM and RAM
    if (layout.memoryX) {
        const auto& c = memory;
        D2D1_COLOR_F vramCol = snap.gpu.hasVram
            ? AlertColor(alerts.vram, pal.labelStrong, pal)
            : pal.label;
        D2D1_COLOR_F ramCol = AlertColor(alerts.ram, pal.labelStrong, pal);

        auto drawDualMemRow = [&](float rowY, const wchar_t* label, bool hasVal, double usedGb, double pct, const D2D1_COLOR_F& col) {
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, label, fmtLabel, D2D1::RectF(c.x, rowY, c.x + 28.0f, rowY + rowH), brAux, false);
            if (!hasVal) {
                brMain->SetColor(pal.label);
                DrawTextFormatted(rt, L"--", fmtValue, D2D1::RectF(c.x + 26.0f, rowY, c.x + c.w, rowY + rowH), brMain, true);
                return;
            }
            wchar_t pctBuf[16]{};
            _snwprintf_s(pctBuf, _countof(pctBuf), _TRUNCATE, L"%.0f%%", pct);
            if (c.w >= 100.0f) {
                const float subRight = c.x + c.w - MeasureTextWidth(pctBuf, fmtValue, true) - 4.0f;
                _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.1fG", usedGb);
                brAux->SetColor(pal.muted);
                DrawTextFormatted(rt, valBuf, m_fmtMinSub, D2D1::RectF(c.x + 24.0f, rowY + 0.3f, subRight, rowY + rowH + 0.3f), brAux, true);
            }
            brMain->SetColor(col);
            DrawTextFormatted(rt, pctBuf, fmtValue, D2D1::RectF(c.x + 26.0f, rowY, c.x + c.w, rowY + rowH), brMain, true);
        };

        drawDualMemRow(yRow1, L"显存", snap.gpu.hasVram, snap.gpu.vramUsedGb, snap.gpu.vramPercent, vramCol);
        drawDualMemRow(yRow2, L"内存", true, snap.ramUsedGb, snap.ramPercent, ramCol);
    }

    // Network
    if (layout.networkX) {
        const ColBox c{pad + layout.networkX, 61.0f};
        float arrowX = c.x + 3.5f;

        bool upHigh = snap.netUpBps >= 20480.0;
        D2D1_COLOR_F upArrCol = pal.netUp;
        if (!upHigh) upArrCol.a *= 0.82f;
        brMain->SetColor(upArrCol);
        DrawVectorArrow(rt, m_roundStroke, arrowX, yRow1 + rowH * 0.5f, true, brMain);
        FormatSpeedCompact(snap.netUpBps, valBuf, _countof(valBuf), false);
        D2D1_COLOR_F upTxt = pal.labelStrong;
        upTxt.a = light ? 0.78f : 0.80f;
        brMain->SetColor(upTxt);
        DrawTextFormatted(rt, valBuf, fmtSubVal, D2D1::RectF(c.x + 10.0f, yRow1, c.x + c.w, yRow1 + rowH), brMain, true);

        bool downHigh = snap.netDownBps >= 20480.0;
        D2D1_COLOR_F downArrCol = pal.netDown;
        if (!downHigh) downArrCol.a *= 0.82f;
        brMain->SetColor(downArrCol);
        DrawVectorArrow(rt, m_roundStroke, arrowX, yRow2 + rowH * 0.5f, false, brMain);
        FormatSpeedCompact(snap.netDownBps, valBuf, _countof(valBuf), false);
        brMain->SetColor(pal.labelStrong);
        DrawTextFormatted(rt, valBuf, fmtValue, D2D1::RectF(c.x + 10.0f, yRow2, c.x + c.w, yRow2 + rowH), brMain, true);
    }

    // Gold price
    if (layout.goldX) {
        const float x = pad + layout.goldX;
        const float w = 70.0f;

        brMain->SetColor(pal.muted);
        DrawGoldIcon(rt, m_goldFaces, x + 6.2f, yRow1 + rowH * 0.5f, brMain, gold.cnyPerGram > 0.0);

        if (gold.cnyPerGram > 0.0) {
            _snwprintf_s(valBuf, _countof(valBuf), _TRUNCATE, L"%.1f", gold.cnyPerGram);
        } else {
            wcscpy_s(valBuf, L"--");
        }
        brMain->SetColor(gold.cnyPerGram > 0.0 ? pal.labelStrong : pal.label);
        DrawTextFormatted(rt, valBuf, fmtValue, D2D1::RectF(x + 15.0f, yRow1, x + w, yRow1 + rowH), brMain, true);

        brAux->SetColor(pal.muted);
        DrawTextFormatted(rt, L"元/克", fmtLabel, D2D1::RectF(x, yRow2, x + 32.0f, yRow2 + rowH), brAux, false);
        FormatGoldTime(gold, valBuf, _countof(valBuf));
        brMain->SetColor(pal.muted);
        DrawTextFormatted(rt, valBuf, fmtSubVal, D2D1::RectF(x + 30.0f, yRow2, x + w, yRow2 + rowH), brMain, true);
    }
}

bool RenderEngine::RenderWidgetToWindow(
    HWND hwnd,
    POINT ptScreen,
    UINT dpi,
    const AppConfig& cfg,
    const SystemSnapshot& snap,
    const WidgetLayout& layout,
    const GoldQuote& gold,
    const AnimatedMetrics& anim,
    float hoverProgress,
    float pressProgress,
    TaskbarTone theme,
    bool barsOnly) {
    const WidgetDimensions dim{layout.Width(cfg.style), layout.heightDip};
    float scale = static_cast<float>(dpi) / 96.0f;
    int wPx = std::max(1, static_cast<int>(std::lround(dim.widthDip * scale)));
    int hPx = std::max(1, static_cast<int>(std::lround(dim.heightDip * scale)));

    if (UsesDCompWindow(hwnd)) {
        const RECT bars{0, static_cast<LONG>(std::floor((dim.heightDip - 6.0f) * scale)),
                        layout.networkX ? static_cast<LONG>(std::ceil(layout.networkX * scale)) : wPx, hPx};
        return RenderToDCompSurface(hwnd, wPx, hPx, dpi, [&](ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brMain, ID2D1SolidColorBrush* brAux, bool partial) {
            DrawWidgetContent(rt, brMain, brAux, dim, cfg, snap, layout, gold, anim, hoverProgress, pressProgress, theme, partial);
        }, barsOnly ? &bars : nullptr);
    }

    if (!EnsureWicTarget(m_widgetTarget, wPx, hPx, dpi)) return false;

    ID2D1RenderTarget* rt = m_widgetTarget.rt;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    DrawWidgetContent(rt, m_widgetTarget.brMain, m_widgetTarget.brAux, dim, cfg, snap, layout, gold, anim, hoverProgress, pressProgress, theme, false);
    if (FAILED(rt->EndDraw())) return false;
    return hwnd ? PresentWicToWindow(hwnd, ptScreen, m_widgetTarget.bitmap, wPx, hPx) : true;
}
