#include "render/render_engine.hpp"
#include "render/palette.hpp"
#include "render/draw_primitives.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>

namespace {

constexpr float padX = 10.0f;
constexpr float padTop = 7.0f;
constexpr float innerW = 332.0f;
constexpr D2D1_RECT_F plots{215.0f, 56.0f, innerW - 16.0f, 315.0f};

std::wstring ShortenNicName(const std::wstring& full) {
    if (full.empty()) return L"网络";
    if (full.find(L"10Gb") != std::wstring::npos) return L"10GbE";
    if (full.find(L"2.5Gb") != std::wstring::npos) return L"2.5GbE";
    if (full.find(L"5Gb") != std::wstring::npos) return L"5GbE";
    if (full.find(L"GbE") != std::wstring::npos || full.find(L"Gigabit") != std::wstring::npos) return L"GbE";
    if (full.find(L"Wi-Fi") != std::wstring::npos || full.find(L"Wireless") != std::wstring::npos) return L"Wi-Fi";
    if (full.size() > 14) {
        return full.substr(0, 13) + L"…";
    }
    return full;
}

} // namespace

void RenderEngine::DrawFlyoutContent(
    ID2D1RenderTarget* rt,
    ID2D1SolidColorBrush* brMain,
    ID2D1SolidColorBrush* brAux,
    UINT dpi,
    const AppConfig& cfg,
    const SystemSnapshot& snap,
    const HistoryBuffer& history,
    const GoldQuote& gold,
    bool autoStartEnabled,
    const FlyoutDisplayOptions& displayOpts,
    const AnimatedMetrics& anim,
    const FlyoutAnimState& flyAnim,
    FlyoutControl hoverCtrl,
    FlyoutControl pressedCtrl,
    int sheetHoverIdx,
    FlyoutHitMap& outHitMap) {
    outHitMap = {};

    const float scale = static_cast<float>(dpi) / 96.0f;
    const bool light = ResolveEffectiveLightTheme(cfg);
    const Palette pal = MakePalette(light);
    const auto alerts = anim.initialized ? anim.alerts : MetricAlerts::From(snap);

    constexpr float innerH = 364.0f;
    constexpr float cornerR = 14.0f;

    // The translucent shell and its seven shadow layers are identical for
    // every animation frame at a given DPI and theme.
    auto drawShell = [&](ID2D1RenderTarget* target) {
        DrawCardShadow(target, brMain, padX, padTop, innerW, innerH, cornerR, light);
        D2D1_MATRIX_3X2_F base{};
        target->GetTransform(&base);
        target->SetTransform(D2D1::Matrix3x2F::Translation(padX, padTop) * base);
        auto outer = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, innerW - 0.5f, innerH - 0.5f), cornerR, cornerR);
        brMain->SetColor(pal.flyBg);
        target->FillRoundedRectangle(&outer, brMain);
        brMain->SetColor(pal.flyBorder);
        target->DrawRoundedRectangle(&outer, brMain, 1.0f);
        brMain->SetColor(pal.flyHighlight);
        target->DrawLine(D2D1::Point2F(16.0f, 1.5f), D2D1::Point2F(innerW - 16.0f, 1.5f), brMain, 1.0f);
        target->SetTransform(base);
    };

    D2D1_MATRIX_3X2_F prevTransform{};
    rt->GetTransform(&prevTransform);
    if (rt == m_d2dDc && (!m_flyoutBackground || m_backgroundDpi != dpi || m_backgroundLight != light)) {
        m_flyoutBackground.Reset();
        const auto dim = FlyoutDimensions();
        auto pixels = D2D1::SizeU(std::lround(dim.widthDip * scale), std::lround(dim.heightDip * scale));
        Microsoft::WRL::ComPtr<ID2D1BitmapRenderTarget> bg;
        if (SUCCEEDED(rt->CreateCompatibleRenderTarget(nullptr, &pixels, nullptr,
                D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &bg))) {
            bg->SetDpi(96, 96);
            bg->BeginDraw();
            bg->Clear(D2D1::ColorF(0, 0, 0, 0));
            bg->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
            drawShell(bg.Get());
            if (SUCCEEDED(bg->EndDraw()) && SUCCEEDED(bg->GetBitmap(&m_flyoutBackground))) {
                m_backgroundDpi = dpi;
                m_backgroundLight = light;
            }
        }
    }
    if (rt == m_d2dDc && m_flyoutBackground) {
        rt->SetTransform(D2D1::Matrix3x2F::Translation(prevTransform._31, prevTransform._32));
        rt->DrawBitmap(m_flyoutBackground.Get(), nullptr, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    } else {
        drawShell(rt);
    }

    D2D1_MATRIX_3X2_F panelBase = D2D1::Matrix3x2F::Translation(padX, padTop) * prevTransform;
    rt->SetTransform(panelBase);

    const float slide = std::clamp(flyAnim.settingsSlide, 0.0f, 1.0f);
    const float sheetT = std::clamp(flyAnim.sheetOpen, 0.0f, 1.0f);
    const bool sheetInteractive = (slide >= 0.5f && sheetT >= 0.5f);
    const bool overviewInteractive = (slide < 0.5f);
    const bool settingsInteractive = (slide >= 0.5f && !sheetInteractive);
    const D2D1_RECT_F pageClip = D2D1::RectF(1.0f, 1.0f, innerW - 1.0f, innerH - 1.0f);

    auto toHitRect = [&](float pageOffX, float x1, float y1, float x2, float y2) -> RECT {
        x1 = std::clamp(x1 + pageOffX, pageClip.left, pageClip.right);
        x2 = std::clamp(x2 + pageOffX, pageClip.left, pageClip.right);
        y1 = std::clamp(y1, pageClip.top, pageClip.bottom);
        y2 = std::clamp(y2, pageClip.top, pageClip.bottom);
        return RECT{
            static_cast<LONG>(std::lround((padX + x1) * scale)),
            static_cast<LONG>(std::lround((padTop + y1) * scale)),
            static_cast<LONG>(std::lround((padX + x2) * scale)),
            static_cast<LONG>(std::lround((padTop + y2) * scale)),
        };
    };

    auto ctrlHoverT = [&](FlyoutControl c) -> float {
        int idx = static_cast<int>(c);
        return (idx >= 0 && idx < static_cast<int>(FlyoutControl::Count))
            ? std::clamp(flyAnim.ctrlHover[idx], 0.0f, 1.0f)
            : 0.0f;
    };
    auto ctrlPressT = [&](FlyoutControl c) -> float {
        int idx = static_cast<int>(c);
        return (idx >= 0 && idx < static_cast<int>(FlyoutControl::Count))
            ? std::clamp(flyAnim.ctrlPress[idx], 0.0f, 1.0f)
            : 0.0f;
    };

    // Clip sliding pages cleanly inside inner panel bounds
    rt->PushAxisAlignedClip(pageClip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    // =========================================================================
    // PAGE 0: B1 SWISS INSTRUMENT OVERVIEW
    // =========================================================================
    if (slide < 0.996f) {
        const float pageOffX = -slide * innerW;
        rt->SetTransform(D2D1::Matrix3x2F::Translation(pageOffX, 0.0f) * panelBase);

        // Header
        {
            // Center the pulse over the hardware icons, with the title in the label column.
            constexpr D2D1_POINT_2F pulse[] = {
                {19.75f, 22.5f}, {24.6f, 22.5f}, {27.5f, 15.0f},
                {31.4f, 29.0f}, {34.0f, 21.7f}, {38.25f, 21.7f}
            };
            brMain->SetColor(pal.accentCpu);
            for (size_t i = 1; i < std::size(pulse); ++i) {
                rt->DrawLine(pulse[i - 1], pulse[i], brMain, 1.65f, m_roundStroke);
            }

            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, L"系统概览", m_fmtFlyTitle, D2D1::RectF(52.0f, 10.0f, 190.0f, 34.0f), brMain, false);

            // Top-right gear button (26x26)
            const float gx1 = innerW - 38.0f, gy1 = 9.0f, gx2 = innerW - 12.0f, gy2 = 35.0f;
            float gh = ctrlHoverT(FlyoutControl::GearBtn);
            float gp = ctrlPressT(FlyoutControl::GearBtn);
            if (gh > 0.01f || gp > 0.01f) {
                D2D1_COLOR_F bg = pal.rowHover;
                bg.a *= std::max(gh, gp * 1.45f);
                float ins = gp * 0.6f;
                D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(gx1 + ins, gy1 + ins, gx2 - ins, gy2 - ins), 7.0f, 7.0f);
                brMain->SetColor(bg);
                rt->FillRoundedRectangle(&rr, brMain);
            }
            brMain->SetColor(anim::LerpColor(pal.label, pal.labelStrong, std::max(gh, gp)));
            DrawGearIcon(rt, m_roundStroke, (gx1 + gx2) * 0.5f, (gy1 + gy2) * 0.5f, brMain);

            if (overviewInteractive) {
                outHitMap.controls[static_cast<int>(FlyoutControl::GearBtn)] = toHitRect(pageOffX, gx1, gy1, gx2, gy2);
            }
        }

        auto drawRowWash = [&](int rowIdx, float y1, float y2) {
            float t = std::clamp(flyAnim.rowHover[rowIdx], 0.0f, 1.0f);
            if (t > 0.01f) {
                D2D1_COLOR_F c = pal.rowHover;
                c.a *= t;
                brMain->SetColor(c);
                D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(8.0f, y1, innerW - 8.0f, y2), 10.0f, 10.0f);
                rt->FillRoundedRectangle(&rr, brMain);
            }
            if (overviewInteractive) {
                outHitMap.overviewRows[rowIdx] = toHitRect(pageOffX, 8.0f, y1, innerW - 8.0f, y2);
            }
        };

        auto drawIconWell = [&](float x, float y) {
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x, y, x + 28.0f, y + 28.0f), 8.0f, 8.0f);
            brMain->SetColor(pal.iconWell);
            rt->FillRoundedRectangle(&rr, brMain);
        };

        constexpr float tempRight = plots.left - 13.0f;
        // Reserve the same space for 99°C, 100°C and an unavailable sensor.
        constexpr float tempWidth = 38.0f;
        constexpr float modelLeft = 82.0f;
        constexpr float modelRight = tempRight - tempWidth - 5.0f;
        auto drawTempPill = [&](float yCenter, double tempC) {
            wchar_t tbuf[24]{};
            _snwprintf_s(tbuf, _countof(tbuf), _TRUNCATE, L"%.0f°C", tempC);
            constexpr float x = tempRight - tempWidth;
            float ph = 16.0f;
            float py = yCenter - ph * 0.5f;

            D2D1_COLOR_F bg{}, fg{};
            PickTempBadgeColors(tempC, pal, bg, fg);
            brMain->SetColor(bg);
            D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(x, py, tempRight, py + ph), ph * 0.5f, ph * 0.5f);
            rt->FillRoundedRectangle(&pill, brMain);

            brMain->SetColor(fg);
            DrawTextFormatted(rt, tbuf, m_fmtFlyBadge, D2D1::RectF(x, py - 0.5f, tempRight, py + ph), brMain, true);
        };

        const double dispVramPct = anim.initialized ? anim.vramPct : (snap.gpu.hasVram ? snap.gpu.vramPercent : 0.0);
        const double dispRamPct = anim.initialized ? anim.ramPct : snap.ramPercent;
        const float slideOffset = anim.historySlide;

        wchar_t buf[64]{};

        auto fitModel = [&](hardware_name::Device device, const std::wstring& raw) -> std::wstring {
            const auto names = m_names.Candidates(device, raw);
            auto fits = [&](const std::wstring& name) {
                return MeasureTextWidth(name.c_str(), m_fmtFlyCardLabel, false) <= modelRight - modelLeft;
            };
            for (const auto& name : names) {
                if (fits(name)) return name;
            }
            // Preserve the identifying tail on unusually long or unknown names.
            const auto& last = names.back();
            std::wstring result = L"…";
            for (size_t i = last.size(); i > 0;) {
                --i;
                if (i && IS_LOW_SURROGATE(last[i]) && IS_HIGH_SURROGATE(last[i - 1])) --i;
                auto shorter = L"…" + last.substr(i);
                if (!fits(shorter)) break;
                result = std::move(shorter);
            }
            return result;
        };
        auto drawModel = [&](size_t slot, const wchar_t* label, const std::wstring& raw,
                             float y, bool hasTemp, double temp) {
            auto& model = m_models[slot];
            if (model.raw != raw) {
                const auto device = slot == 0 ? hardware_name::Device::Cpu : hardware_name::Device::Gpu;
                model = {raw, fitModel(device, raw)};
            }
            if (slide == 0.0f && model.display != raw && !model.display.empty()) {
                outHitMap.modelRects[slot] = toHitRect(pageOffX, modelLeft, y, modelRight, y + 16);
            }
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, label, m_fmtFlyCardLabel, D2D1::RectF(52, y, modelLeft, y + 16), brAux, false);
            if (hasTemp) drawTempPill(y + 8, temp);
            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, model.display.c_str(), m_fmtFlyCardLabel,
                D2D1::RectF(modelLeft, y, modelRight, y + 16), brMain, false);
        };

        // ---- Row 0: CPU ----
        {
            const float y1 = 44.0f, y2 = snap.HasDualGpu() ? 102.0f : 104.0f;
            drawRowWash(0, y1, y2);
            drawIconWell(15.0f, 54.0f);
            brMain->SetColor(pal.label);
            DrawCpuIcon(rt, m_roundStroke, 29.0f, 68.0f, brMain);

            drawModel(0, L"CPU", snap.cpuName, 50, snap.hasCpuTemp, snap.cpuTempC);

            D2D1_COLOR_F cpuTxtCol = AlertColor(alerts.cpu, pal.labelStrong, pal);
            D2D1_COLOR_F cpuSigCol = AlertColor(alerts.cpu, pal.accentCpu, pal);
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f", snap.cpuPercent);
            float bigW = MeasureTextWidth(buf, m_fmtFlyCardBig, true);
            brMain->SetColor(cpuTxtCol);
            DrawTextFormatted(rt, buf, m_fmtFlyCardBig, D2D1::RectF(52.0f, 67.0f, 52.0f + bigW + 3.0f, 96.0f), brMain, true);

            brAux->SetColor(pal.muted);
            DrawTextFormatted(rt, L"%", m_fmtFlyUnit, D2D1::RectF(52.0f + bigW + 1.5f, 74.5f, 52.0f + bigW + 16.0f, 94.0f), brAux, false);

            if (snap.hasCpuFreq) {
                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.2f GHz", snap.cpuFreqGhz);
                float subLeft = 52.0f + bigW + 19.0f;
                if (subLeft < 196.0f) {
                    DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(subLeft, 76.0f, 199.0f, 93.0f), brAux, true);
                }
            }

            DrawMicroBarHistogram(rt, brMain,
                D2D1::RectF(plots.left, plots.top, plots.right, 92.0f),
                history.count, [&](size_t i) { return history.GetOrdered(history.cpu, i); },
                anim.scale.cpu, cpuSigCol, slideOffset);
        }

        // Two compact rows share the original GPU + dedicated memory area.
        if (snap.HasDualGpu()) {
            auto drawAdapter = [&](int index, float y, const GpuMetrics& card, const auto& samples,
                                   const wchar_t* label, D2D1_COLOR_F accent) {
                drawRowWash(index, y, y + 53);
                drawIconWell(15, y + 13);
                brMain->SetColor(pal.label);
                DrawGpuIcon(rt, m_roundStroke, 29, y + 27, brMain);
                drawModel(index == 1 ? 1 : 2, label, card.name, y + 2, card.hasTemp, card.tempC);

                if (card.hasUsage) {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE,
                        card.percent < 10 ? L"%.1f" : L"%.0f", card.percent);
                } else {
                    wcscpy_s(buf, L"--");
                }
                brMain->SetColor(card.hasUsage ? AlertColor(AlertMix::Load(card.percent), pal.labelStrong, pal) : pal.muted);
                DrawTextFormatted(rt, buf, m_fmtFlyCardBig, D2D1::RectF(52, y + 18, 97, y + 48), brMain, true);
                if (card.hasUsage) {
                    const float x = 54 + MeasureTextWidth(buf, m_fmtFlyCardBig, true);
                    brAux->SetColor(pal.muted);
                    DrawTextFormatted(rt, L"%", m_fmtFlyUnit, D2D1::RectF(x, y + 26, 111, y + 46), brAux, false);
                }

                auto memory = [&](const wchar_t* kind, float top, bool valid) {
                    brAux->SetColor(pal.label);
                    DrawTextFormatted(rt, kind, m_fmtFlyTiny, D2D1::RectF(109, top, 134, top + 16), brAux, false);
                    brMain->SetColor(valid ? pal.labelStrong : pal.muted);
                    DrawTextFormatted(rt, valid ? buf : L"--", m_fmtFlyTiny,
                        D2D1::RectF(135, top, plots.left - 2.0f, top + 16), brMain, true);
                };
                if (card.vramTotalGb < 4) {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.0f / %.0f MB",
                        card.vramUsedGb * 1024, card.vramTotalGb * 1024);
                } else {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f / %.0f GB", card.vramUsedGb, card.vramTotalGb);
                }
                memory(L"专用", y + 18, card.hasVram);
                if (card.sharedBytes < (1ULL << 30)) {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.0f MB", card.sharedBytes / 1048576.0);
                } else {
                    FormatBytesShort(card.sharedBytes, buf, _countof(buf));
                }
                memory(L"共享", y + 32, card.hasShared);

                DrawMicroBarHistogram(rt, brMain, D2D1::RectF(plots.left, y + 8, plots.right, y + 44),
                    history.count, [&](size_t i) { return history.GetOrdered(samples, i); },
                    anim.scale.gpu, AlertColor(AlertMix::Load(card.percent), accent, pal), slideOffset);
            };
            drawAdapter(1, 103, snap.gpu, history.gpu, L"独显", pal.accentGpu);
            drawAdapter(4, 157, snap.igpu, history.igpu, L"核显", pal.accentCpu);
        } else {
            const float y1 = 106.0f, y2 = 166.0f;
            drawRowWash(1, y1, y2);
            drawIconWell(15.0f, 116.0f);
            brMain->SetColor(pal.label);
            DrawGpuIcon(rt, m_roundStroke, 29.0f, 130.0f, brMain);

            drawModel(1, L"GPU", snap.gpu.name, 112, snap.gpu.hasTemp, snap.gpu.tempC);

            D2D1_COLOR_F gpuTxtCol = AlertColor(alerts.gpu, pal.labelStrong, pal);
            D2D1_COLOR_F gpuSigCol = AlertColor(alerts.gpu, pal.accentGpu, pal);
            float bigW = 24.0f;
            if (snap.gpu.hasUsage) {
                if (snap.gpu.percent < 10.0) {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f", snap.gpu.percent);
                } else {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.0f", snap.gpu.percent);
                }
                bigW = MeasureTextWidth(buf, m_fmtFlyCardBig, true);
                brMain->SetColor(gpuTxtCol);
                DrawTextFormatted(rt, buf, m_fmtFlyCardBig, D2D1::RectF(52.0f, 129.0f, 52.0f + bigW + 3.0f, 158.0f), brMain, true);
                brAux->SetColor(pal.muted);
                DrawTextFormatted(rt, L"%", m_fmtFlyUnit, D2D1::RectF(52.0f + bigW + 1.5f, 136.5f, 52.0f + bigW + 16.0f, 156.0f), brAux, false);
            } else {
                brMain->SetColor(pal.muted);
                DrawTextFormatted(rt, L"--", m_fmtFlyCardBig, D2D1::RectF(52.0f, 129.0f, 92.0f, 158.0f), brMain, true);
            }

            if (snap.gpu.hasVram) {
                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"显存 %.0f%%", snap.gpu.vramPercent);
                float subLeft = 52.0f + bigW + 19.0f;
                if (subLeft < 196.0f) {
                    brAux->SetColor(pal.muted);
                    DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(subLeft, 138.0f, 199.0f, 155.0f), brAux, true);
                }
            }

            DrawMicroBarHistogram(rt, brMain,
                D2D1::RectF(plots.left, 118.0f, plots.right, 154.0f),
                history.count, [&](size_t i) { return history.GetOrdered(history.gpu, i); },
                anim.scale.gpu, gpuSigCol, slideOffset);
        }

        // Hairline divider
        brMain->SetColor(pal.divider);
        const float dividerY = snap.HasDualGpu() ? 213.0f : 171.5f;
        rt->DrawLine(D2D1::Point2F(16, dividerY), D2D1::Point2F(innerW - 16, dividerY), brMain, 1.0f);

        // ---- Row 2: 24-Segment VRAM & RAM Precision Meters ----
        drawRowWash(2, dividerY + 3, 254);
        if (!snap.HasDualGpu()) {

            // VRAM
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, L"显存 VRAM", m_fmtFlyCardLabel, D2D1::RectF(16.0f, 183.0f, 124.0f, 199.0f), brAux, false);
            D2D1_COLOR_F vramTxtCol = snap.gpu.hasVram ? AlertColor(alerts.vram, pal.labelStrong, pal) : pal.muted;
            D2D1_COLOR_F vramSigCol = snap.gpu.hasVram ? AlertColor(alerts.vram, pal.accentVram, pal) : pal.muted;

            if (snap.gpu.hasVram) {
                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.0f%%", snap.gpu.vramPercent);
                float pctW = MeasureTextWidth(buf, m_fmtValue, true);
                brMain->SetColor(vramTxtCol);
                DrawTextFormatted(rt, buf, m_fmtValue, D2D1::RectF(innerW - 16.0f - pctW - 4.0f, 183.0f, innerW - 16.0f, 199.0f), brMain, true);

                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f / %.0f GB", snap.gpu.vramUsedGb, snap.gpu.vramTotalGb);
                brAux->SetColor(pal.muted);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(126.0f, 183.5f, innerW - 16.0f - pctW - 8.0f, 199.0f), brAux, true);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            } else {
                brAux->SetColor(pal.muted);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                DrawTextFormatted(rt, L"不可用", m_fmtFlyTiny, D2D1::RectF(160.0f, 183.5f, innerW - 16.0f, 199.0f), brAux, false);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            DrawSegmentedMeter(rt, 16.0f, 203.0f, innerW - 32.0f, 6.5f, snap.gpu.hasVram ? dispVramPct : 0.0, anim::kOverviewSegments, pal.trackBg, vramSigCol, brMain);

        }
        {
            // RAM
            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, L"物理内存 RAM", m_fmtFlyCardLabel, D2D1::RectF(16.0f, 218.0f, 124.0f, 234.0f), brAux, false);
            D2D1_COLOR_F ramTxtCol = AlertColor(alerts.ram, pal.labelStrong, pal);
            D2D1_COLOR_F ramSigCol = AlertColor(alerts.ram, pal.accentRam, pal);

            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.0f%%", snap.ramPercent);
            float ramPctW = MeasureTextWidth(buf, m_fmtValue, true);
            brMain->SetColor(ramTxtCol);
            DrawTextFormatted(rt, buf, m_fmtValue, D2D1::RectF(innerW - 16.0f - ramPctW - 4.0f, 218.0f, innerW - 16.0f, 234.0f), brMain, true);

            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.1f / %.1f GB", snap.ramUsedGb, snap.ramTotalGb);
            brAux->SetColor(pal.muted);
            m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(126.0f, 218.5f, innerW - 16.0f - ramPctW - 8.0f, 234.0f), brAux, true);
            m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

            DrawSegmentedMeter(rt, 16.0f, 238.0f, innerW - 32.0f, 6.5f, dispRamPct, anim::kOverviewSegments, pal.trackBg, ramSigCol, brMain);
        }

        // Hairline divider
        brMain->SetColor(pal.divider);
        rt->DrawLine(D2D1::Point2F(16.0f, 259.5f), D2D1::Point2F(innerW - 16.0f, 259.5f), brMain, 1.0f);

        // ---- Row 3: Network ----
        {
            const float y1 = 264.0f, y2 = 326.0f;
            drawRowWash(3, y1, y2);
            drawIconWell(15.0f, 275.0f);
            brMain->SetColor(pal.label);
            DrawNetIcon(rt, m_roundStroke, 29.0f, 289.0f, brMain);

            brAux->SetColor(pal.label);
            DrawTextFormatted(rt, L"网络", m_fmtFlyCardLabel, D2D1::RectF(52.0f, 269.0f, 84.0f, 284.0f), brAux, false);

            wchar_t downTot[32]{};
            FormatBytesShort(snap.netSessionDownBytes, downTot, _countof(downTot));
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"已下载 %ls", downTot);
            brAux->SetColor(pal.muted);
            DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(83.0f, 269.5f, 198.0f, 284.0f), brAux, true);

            // Upload speed
            brMain->SetColor(pal.netUp);
            DrawVectorArrow(rt, m_roundStroke, 55.5f, 294.0f, true, brMain);
            FormatSpeedCompact(snap.netUpBps, buf, _countof(buf), true);
            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, buf, m_fmtFlyCardLabel, D2D1::RectF(63.0f, 286.0f, 196.0f, 302.0f), brMain, true);

            // Download speed
            brMain->SetColor(pal.netDown);
            DrawVectorArrow(rt, m_roundStroke, 55.5f, 310.0f, false, brMain);
            FormatSpeedCompact(snap.netDownBps, buf, _countof(buf), true);
            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, buf, m_fmtFlyCardLabel, D2D1::RectF(63.0f, 302.0f, 196.0f, 318.0f), brMain, true);

            const double maxNet = anim.scale.network;
            const auto netRect = D2D1::RectF(plots.left, 275.0f, plots.right, plots.bottom);
            DrawSparkline(rt, m_d2dFactory, m_roundStroke, brMain,
                netRect, history.count, [&](size_t i) { return history.GetOrdered(history.netUp, i); },
                maxNet, pal.netUp, true, slideOffset, false);
            DrawSparkline(rt, m_d2dFactory, m_roundStroke, brMain,
                netRect, history.count, [&](size_t i) { return history.GetOrdered(history.netDown, i); },
                maxNet, pal.netDown, false, slideOffset, true);
        }

        // ---- Gold quote or hardware and traffic summary ----
        {
            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(16.0f, 331.5f), D2D1::Point2F(innerW - 16.0f, 331.5f), brMain, 1.0f);

            brAux->SetColor(pal.muted);
            if (cfg.showGoldPrice) {
                const bool hasQuote = gold.cnyPerGram > 0.0;
                brMain->SetColor(pal.muted);
                DrawGoldIcon(rt, m_goldFaces, 23, 347, brMain, hasQuote);
                brMain->SetColor(pal.label);
                DrawTextFormatted(rt, L"国际金价", m_fmtFlyCardLabel, D2D1::RectF(36, 335, 88, 359), brMain, false);
                FormatGoldTime(gold, buf, _countof(buf));
                DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(88, 335.5f, 160, 359.5f), brAux, true);

                if (hasQuote) {
                    _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%.2f", gold.cnyPerGram);
                } else {
                    wcscpy_s(buf, L"--");
                }
                brMain->SetColor(hasQuote && gold.fetchSucceeded ? pal.labelStrong : pal.muted);
                DrawTextFormatted(rt, buf, m_fmtValue, D2D1::RectF(174, 335, 282, 359), brMain, true);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                brAux->SetColor(pal.label);
                DrawTextFormatted(rt, L"元/克", m_fmtFlyTiny, D2D1::RectF(284, 335.5f, innerW - 16, 359.5f), brAux, false);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            } else {
                std::wstring hwLine = (snap.HasDualGpu() ? L"双显卡" : m_models[1].display) +
                    L" · " + ShortenNicName(snap.nicName);
                DrawTextFormatted(rt, hwLine.c_str(), m_fmtFlyTiny, D2D1::RectF(16, 335, 212, 358), brAux, false);
                wchar_t upTot[32]{};
                FormatBytesShort(snap.netSessionUpBytes, upTot, _countof(upTot));
                _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"上传 %ls", upTot);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                DrawTextFormatted(rt, buf, m_fmtFlyTiny, D2D1::RectF(214.0f, 335.0f, innerW - 16.0f, 358.0f), brAux, true);
                m_fmtFlyTiny->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }
    }

    // =========================================================================
    // PAGE 1: SELF-CONTAINED IN-PLACE SETTINGS VIEW (ZERO 3RD-LEVEL MENU!)
    // =========================================================================
    if (slide > 0.004f) {
        const float pageOffX = (1.0f - slide) * innerW;
        rt->SetTransform(D2D1::Matrix3x2F::Translation(pageOffX, 0.0f) * panelBase);

        // Settings Header
        {
            const float bx1 = 12.0f, by1 = 7.0f, bx2 = 38.0f, by2 = 33.0f;
            float bh = ctrlHoverT(FlyoutControl::BackBtn);
            float bp = ctrlPressT(FlyoutControl::BackBtn);
            if (bh > 0.01f || bp > 0.01f) {
                D2D1_COLOR_F bg = pal.rowHover;
                bg.a *= std::max(bh, bp * 1.45f);
                float ins = bp * 0.6f;
                D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(bx1 + ins, by1 + ins, bx2 - ins, by2 - ins), 7.0f, 7.0f);
                brMain->SetColor(bg);
                rt->FillRoundedRectangle(&rr, brMain);
            }
            brMain->SetColor(anim::LerpColor(pal.label, pal.labelStrong, std::max(bh, bp)));
            DrawBackChevronIcon(rt, m_roundStroke, (bx1 + bx2) * 0.5f, (by1 + by2) * 0.5f, brMain);
            if (settingsInteractive) {
                outHitMap.controls[static_cast<int>(FlyoutControl::BackBtn)] = toHitRect(pageOffX, bx1, by1, bx2, by2);
            }

            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, L"偏好设置", m_fmtFlyTitle, D2D1::RectF(42.0f, 8.0f, 200.0f, 32.0f), brMain, false);
        }

        constexpr float kRowH = 31.0f;

        // Helper for Segmented Control Row
        auto drawSegGroup = [&](float y, const wchar_t* label, const wchar_t* const* opts,
                                const FlyoutControl* ctrls, int count, int activeIdx, float segW) {
            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, label, m_fmtFlySub, D2D1::RectF(22.0f, y, 134.0f, y + kRowH), brMain, false);

            const float sx2 = innerW - 20.0f;
            const float sx1 = sx2 - segW;
            const float sy1 = y + 4.0f;
            const float sy2 = y + kRowH - 4.0f;
            D2D1_ROUNDED_RECT track = D2D1::RoundedRect(D2D1::RectF(sx1, sy1, sx2, sy2), 6.5f, 6.5f);
            brMain->SetColor(pal.segBg);
            rt->FillRoundedRectangle(&track, brMain);

            const float pad = 2.0f;
            const float optW = (segW - pad * 2.0f) / static_cast<float>(count);
            for (int i = 0; i < count; ++i) {
                float ox1 = sx1 + pad + static_cast<float>(i) * optW;
                float ox2 = ox1 + optW;
                float oy1 = sy1 + pad;
                float oy2 = sy2 - pad;
                bool active = (i == activeIdx);
                float hT = ctrlHoverT(ctrls[i]);
                float pT = ctrlPressT(ctrls[i]);

                if (active) {
                    float ins = pT * 0.4f;
                    D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(ox1 + ins, oy1 + ins, ox2 - ins, oy2 - ins), 5.0f, 5.0f);
                    brMain->SetColor(pal.segActive);
                    rt->FillRoundedRectangle(&pill, brMain);
                    brMain->SetColor(pal.segActiveBorder);
                    rt->DrawRoundedRectangle(&pill, brMain, 0.75f);
                } else if (hT > 0.01f) {
                    D2D1_COLOR_F hc = pal.rowHover;
                    hc.a *= hT;
                    D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(ox1, oy1, ox2, oy2), 5.0f, 5.0f);
                    brMain->SetColor(hc);
                    rt->FillRoundedRectangle(&pill, brMain);
                }

                brAux->SetColor(active ? pal.labelStrong : anim::LerpColor(pal.label, pal.labelStrong, hT * 0.7f));
                DrawTextFormatted(rt, opts[i], m_fmtFlyBtn, D2D1::RectF(ox1, oy1, ox2, oy2), brAux, true);

                if (settingsInteractive) {
                    outHitMap.controls[static_cast<int>(ctrls[i])] = toHitRect(pageOffX, ox1, sy1, ox2, sy2);
                }
            }
        };

        // Group 1: appearance, rate, CPU/GPU sub-rows and display position.
        {
            const float g1Top = 40.0f;
            const float g1Bot = g1Top + kRowH * 6.0f;
            D2D1_ROUNDED_RECT grp = D2D1::RoundedRect(D2D1::RectF(12.0f, g1Top, innerW - 12.0f, g1Bot), 10.0f, 10.0f);
            brMain->SetColor(pal.wellBg);
            rt->FillRoundedRectangle(&grp, brMain);

            const wchar_t* styleOpts[2] = { L"无框", L"胶囊" };
            const FlyoutControl styleCtrls[2] = { FlyoutControl::SegStyleMinimal, FlyoutControl::SegStyleCapsule };
            drawSegGroup(g1Top, L"任务栏风格", styleOpts, styleCtrls, 2, (cfg.style == VisualStyle::Minimal) ? 0 : 1, 104.0f);

            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(22.0f, g1Top + kRowH), D2D1::Point2F(innerW - 22.0f, g1Top + kRowH), brMain, 1.0f);

            const wchar_t* themeOpts[3] = { L"自动", L"浅色", L"深色" };
            const FlyoutControl themeCtrls[3] = { FlyoutControl::SegThemeAuto, FlyoutControl::SegThemeLight, FlyoutControl::SegThemeDark };
            int themeIdx = (cfg.theme == ThemeMode::Light) ? 1 : (cfg.theme == ThemeMode::Dark ? 2 : 0);
            const auto themeLabel = cfg.style == VisualStyle::Minimal ? L"浮窗与菜单主题" : L"外观主题";
            drawSegGroup(g1Top + kRowH, themeLabel, themeOpts, themeCtrls, 3, themeIdx, 138.0f);

            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(22.0f, g1Top + kRowH * 2.0f), D2D1::Point2F(innerW - 22.0f, g1Top + kRowH * 2.0f), brMain, 1.0f);

            const wchar_t* rateOpts[3] = { L"0.5s", L"1s", L"2s" };
            const FlyoutControl rateCtrls[3] = { FlyoutControl::SegRate500, FlyoutControl::SegRate1000, FlyoutControl::SegRate2000 };
            int rateIdx = (cfg.refreshMs <= 600) ? 0 : (cfg.refreshMs >= 1600 ? 2 : 1);
            drawSegGroup(g1Top + kRowH * 2.0f, L"刷新频率", rateOpts, rateCtrls, 3, rateIdx, 138.0f);

            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(22.0f, g1Top + kRowH * 3.0f), D2D1::Point2F(innerW - 22.0f, g1Top + kRowH * 3.0f), brMain, 1.0f);

            const wchar_t* row2Opts[] = { L"自动", L"温度", L"主频", L"内存", L"隐藏" };
            const FlyoutControl row2Ctrls[] = {
                FlyoutControl::SegRow2Auto,
                FlyoutControl::SegRow2Temp,
                FlyoutControl::SegRow2Freq,
                FlyoutControl::SegRow2Mem,
                FlyoutControl::SegRow2Hide,
            };
            int row2Idx = 0;
            if (cfg.row2Col1 == Row2Col1Mode::CpuTemp) row2Idx = 1;
            else if (cfg.row2Col1 == Row2Col1Mode::CpuFreq) row2Idx = 2;
            else if (cfg.row2Col1 == Row2Col1Mode::MemPct) row2Idx = 3;
            else if (cfg.row2Col1 == Row2Col1Mode::Hide) row2Idx = 4;
            drawSegGroup(g1Top + kRowH * 3.0f, L"CPU 副行", row2Opts, row2Ctrls, 5, row2Idx, 204.0f);

            const float gpuY = g1Top + kRowH * 4.0f;
            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(22, gpuY), D2D1::Point2F(innerW - 22, gpuY), brMain, 1.0f);
            const bool dual = snap.HasDualGpu();
            const wchar_t* gpuOpts[] = { L"核显", L"温度", L"隐藏" };
            const FlyoutControl gpuCtrls[] = { FlyoutControl::SegGpuIntegrated,
                FlyoutControl::SegGpuTemp, FlyoutControl::SegGpuHide };
            const auto mode = cfg.EffectiveGpuRow(dual);
            const int selected = mode == GpuRowMode::Integrated ? 0 : (mode == GpuRowMode::Temperature ? 1 : 2);
            const int first = dual ? 0 : 1;
            drawSegGroup(gpuY, L"GPU 副行", gpuOpts + first, gpuCtrls + first,
                3 - first, selected - first, dual ? 138.0f : 104.0f);

            const float dispY = g1Top + kRowH * 5.0f;
            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(22.0f, dispY), D2D1::Point2F(innerW - 22.0f, dispY), brMain, 1.0f);

            const int dCount = std::clamp(displayOpts.count, 2, 4);
            const wchar_t* dispLabels[4] = {
                displayOpts.labels[0].c_str(),
                displayOpts.labels[1].c_str(),
                displayOpts.labels[2].c_str(),
                displayOpts.labels[3].c_str(),
            };
            const FlyoutControl dispCtrls[4] = {
                FlyoutControl::SegDisp0,
                FlyoutControl::SegDisp1,
                FlyoutControl::SegDisp2,
                FlyoutControl::SegDisp3,
            };
            const float dispSegW = displayOpts.usesSheet
                ? 150.0f
                : ((dCount == 2) ? 104.0f : ((dCount == 3) ? 138.0f : 174.0f));
            drawSegGroup(dispY, L"显示位置", dispLabels, dispCtrls, dCount, displayOpts.activeIndex, dispSegW);
        }

        // Group 2: toggle switches
        {
            const float g2Top = 234.0f;
            const float g2Bot = g2Top + kRowH * 3.0f;
            D2D1_ROUNDED_RECT grp = D2D1::RoundedRect(D2D1::RectF(12.0f, g2Top, innerW - 12.0f, g2Bot), 10.0f, 10.0f);
            brMain->SetColor(pal.wellBg);
            rt->FillRoundedRectangle(&grp, brMain);

            struct ToggleRowSpec {
                const wchar_t* label;
                FlyoutControl ctrl;
                bool on;
            };
            const ToggleRowSpec rows[] = {
                { L"任务栏底部状态微条", FlyoutControl::ToggleMiniBars, cfg.showMiniBars },
                { L"显示国际金价（元/克）", FlyoutControl::ToggleGold, cfg.showGoldPrice },
                { L"开机自动启动", FlyoutControl::ToggleAutoStart, autoStartEnabled },
            };

            const D2D1_COLOR_F offThumb = light ? Rgba(110, 113, 124, 1.0f) : Rgba(168, 172, 182, 1.0f);
            const D2D1_COLOR_F onThumb = Rgba(255, 255, 255, 1.0f);

            for (size_t i = 0; i < std::size(rows); ++i) {
                float ry = g2Top + static_cast<float>(i) * kRowH;
                if (i > 0) {
                    brMain->SetColor(pal.divider);
                    rt->DrawLine(D2D1::Point2F(22.0f, ry), D2D1::Point2F(innerW - 22.0f, ry), brMain, 1.0f);
                }

                float hT = ctrlHoverT(rows[i].ctrl);
                if (hT > 0.01f) {
                    D2D1_COLOR_F hc = pal.rowHover;
                    hc.a *= hT;
                    brMain->SetColor(hc);
                    D2D1_ROUNDED_RECT hr = D2D1::RoundedRect(D2D1::RectF(15.0f, ry + 2.0f, innerW - 15.0f, ry + kRowH - 2.0f), 7.0f, 7.0f);
                    rt->FillRoundedRectangle(&hr, brMain);
                }

                brMain->SetColor(pal.labelStrong);
                DrawTextFormatted(rt, rows[i].label, m_fmtFlySub, D2D1::RectF(22.0f, ry, 258.0f, ry + kRowH), brMain, false);

                float prog = flyAnim.togglesInitialized
                    ? std::clamp(flyAnim.togglePos[i], 0.0f, 1.0f)
                    : (rows[i].on ? 1.0f : 0.0f);
                DrawToggleSwitch(rt, innerW - 54.0f, ry + (kRowH - 18.0f) * 0.5f, 34.0f, 18.0f, prog,
                    pal.trackBg, pal.accentCpu, offThumb, onThumb, brMain);

                if (settingsInteractive) {
                    outHitMap.controls[static_cast<int>(rows[i].ctrl)] = toHitRect(pageOffX, 14.0f, ry, innerW - 14.0f, ry + kRowH);
                }
            }
        }

        // Clean Footer (Hint + Reset Position + Exit — NO redundant 3rd-level menu!)
        {
            auto drawFooterBtn = [&](FlyoutControl c, float x1, float x2, const wchar_t* label, bool danger) {
                const float y1 = 333.0f, y2 = 357.0f;
                float hT = ctrlHoverT(c);
                float pT = ctrlPressT(c);
                if (hT > 0.01f || pT > 0.01f) {
                    D2D1_COLOR_F bg = danger ? pal.badgeHotBg : pal.rowHover;
                    bg.a *= std::max(hT, pT * 1.4f);
                    float ins = pT * 0.5f;
                    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(x1 + ins, y1 + ins, x2 - ins, y2 - ins), 6.0f, 6.0f);
                    brMain->SetColor(bg);
                    rt->FillRoundedRectangle(&rr, brMain);
                }
                D2D1_COLOR_F txt = danger
                    ? anim::LerpColor(pal.label, pal.badgeHotFg, std::max(hT, pT))
                    : anim::LerpColor(pal.label, pal.labelStrong, std::max(hT, pT));
                brAux->SetColor(txt);
                DrawTextFormatted(rt, label, m_fmtFlyBtn, D2D1::RectF(x1, y1, x2, y2), brAux, false);
                if (settingsInteractive) {
                    outHitMap.controls[static_cast<int>(c)] = toHitRect(pageOffX, x1, y1, x2, y2);
                }
            };

            brAux->SetColor(pal.muted);
            DrawTextFormatted(rt, L"Alt+拖动任务栏可微调位置", m_fmtFlyTiny, D2D1::RectF(16.0f, 333.0f, 200.0f, 357.0f), brAux, false);

            drawFooterBtn(FlyoutControl::BtnResetPos, 210.0f, 270.0f, L"重置位置", false);
            drawFooterBtn(FlyoutControl::BtnExit, 274.0f, 320.0f, L"退出", true);
        }

        // ---- Bottom Modal Sheet for 4+ Monitor Picker (stays inside Settings context!) ----
        if (sheetT > 0.004f && !displayOpts.items.empty()) {
            // Dimmed backdrop scrim inside rounded panel
            D2D1_COLOR_F scrimCol = Rgba(12, 14, 20, (light ? 0.24f : 0.48f) * sheetT);
            brMain->SetColor(scrimCol);
            D2D1_ROUNDED_RECT scrimRr = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, innerW - 0.5f, innerH - 0.5f), cornerR, cornerR);
            rt->FillRoundedRectangle(&scrimRr, brMain);

            const float sx1 = 6.0f;
            const float sx2 = innerW - 6.0f;
            constexpr float kItemH = 38.0f;
            constexpr float kListPadY = 5.0f;
            constexpr float kHeaderH = 40.0f;
            constexpr float kMaxListH = 228.0f; // 6 crisp rows visible at once, wheel-scrollable beyond

            const float contentH = static_cast<float>(displayOpts.items.size()) * kItemH + kListPadY * 2.0f;
            const float listH = std::min(contentH, kMaxListH);
            const float sheetH = kHeaderH + listH + 4.0f;
            const float maxScroll = std::max(0.0f, contentH - listH);
            outHitMap.sheetMaxScrollDip = maxScroll;

            const float targetTop = innerH - sheetH - 6.0f;
            const float hiddenTop = innerH + 10.0f;
            const float sy1 = hiddenTop + (targetTop - hiddenTop) * sheetT;
            const float sy2 = sy1 + sheetH;

            // Soft upward elevation shadow under sheet
            for (int s = 3; s >= 1; --s) {
                float ex = static_cast<float>(s) * 1.6f;
                brMain->SetColor(Rgba(8, 12, 22, (light ? 0.045f : 0.14f) * sheetT * (1.0f - static_cast<float>(s - 1) * 0.28f)));
                D2D1_ROUNDED_RECT sh = D2D1::RoundedRect(D2D1::RectF(sx1 - ex * 0.4f, sy1 - ex, sx2 + ex * 0.4f, sy2), 12.0f + ex * 0.3f, 12.0f + ex * 0.3f);
                rt->FillRoundedRectangle(&sh, brMain);
            }

            // Sheet surface (opaque so settings rows beneath never bleed through)
            D2D1_COLOR_F sheetBg = light ? Rgba(253, 253, 255, 1.0f) : Rgba(33, 35, 41, 1.0f);
            D2D1_ROUNDED_RECT sheetRr = D2D1::RoundedRect(D2D1::RectF(sx1, sy1, sx2, sy2), 12.0f, 12.0f);
            brMain->SetColor(sheetBg);
            rt->FillRoundedRectangle(&sheetRr, brMain);
            brMain->SetColor(pal.flyBorder);
            rt->DrawRoundedRectangle(&sheetRr, brMain, 1.0f);

            // Top grab handle
            brMain->SetColor(pal.trackBg);
            D2D1_ROUNDED_RECT handle = D2D1::RoundedRect(
                D2D1::RectF(innerW * 0.5f - 16.0f, sy1 + 6.5f, innerW * 0.5f + 16.0f, sy1 + 10.0f), 1.75f, 1.75f);
            rt->FillRoundedRectangle(&handle, brMain);

            // Header title + count + close button
            wchar_t hdrBuf[64]{};
            _snwprintf_s(hdrBuf, _countof(hdrBuf), _TRUNCATE, L"选择指定显示器 (%u 块)",
                static_cast<unsigned>(displayOpts.items.size()));
            brMain->SetColor(pal.labelStrong);
            DrawTextFormatted(rt, hdrBuf, m_fmtFlyCardLabel,
                D2D1::RectF(sx1 + 12.0f, sy1 + 14.0f, sx2 - 36.0f, sy1 + 36.0f), brMain, true);

            const float cx1 = sx2 - 30.0f, cy1 = sy1 + 14.0f, cx2 = sx2 - 8.0f, cy2 = sy1 + 36.0f;
            float ch = ctrlHoverT(FlyoutControl::SheetCloseBtn);
            float cp = ctrlPressT(FlyoutControl::SheetCloseBtn);
            if (ch > 0.01f || cp > 0.01f) {
                D2D1_COLOR_F bg = pal.rowHover;
                bg.a *= std::max(ch, cp * 1.45f);
                D2D1_ROUNDED_RECT crr = D2D1::RoundedRect(D2D1::RectF(cx1, cy1, cx2, cy2), 6.0f, 6.0f);
                brMain->SetColor(bg);
                rt->FillRoundedRectangle(&crr, brMain);
            }
            brMain->SetColor(anim::LerpColor(pal.label, pal.labelStrong, std::max(ch, cp)));
            DrawCloseXIcon(rt, m_roundStroke, (cx1 + cx2) * 0.5f, (cy1 + cy2) * 0.5f, brMain);

            brMain->SetColor(pal.divider);
            rt->DrawLine(D2D1::Point2F(sx1 + 10.0f, sy1 + kHeaderH - 0.5f), D2D1::Point2F(sx2 - 10.0f, sy1 + kHeaderH - 0.5f), brMain, 1.0f);

            const float listTop = sy1 + kHeaderH;
            const float listBot = listTop + listH;
            if (sheetInteractive) {
                outHitMap.sheetCard = toHitRect(pageOffX, sx1, sy1, sx2, sy2);
                outHitMap.sheetListViewport = toHitRect(pageOffX, sx1 + 2.0f, listTop, sx2 - 2.0f, listBot);
                outHitMap.controls[static_cast<int>(FlyoutControl::SheetCloseBtn)] = toHitRect(pageOffX, cx1, cy1, cx2, cy2);
                outHitMap.sheetItemRects.assign(displayOpts.items.size(), RECT{});
            }

            // Clipped scrollable monitor list
            rt->PushAxisAlignedClip(D2D1::RectF(sx1 + 1.0f, listTop, sx2 - 1.0f, listBot), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

            const float scrollY = std::clamp(flyAnim.sheetScrollY, 0.0f, maxScroll);
            const bool hasScroll = (maxScroll > 0.5f);
            const float rowRight = sx2 - (hasScroll ? 12.0f : 6.0f);

            D2D1_COLOR_F selBg = pal.accentCpu;
            selBg.a = light ? 0.11f : 0.15f;

            for (size_t i = 0; i < displayOpts.items.size(); ++i) {
                const auto& item = displayOpts.items[i];
                const float ry = listTop + kListPadY + static_cast<float>(i) * kItemH - scrollY;
                if (ry + kItemH < listTop - 2.0f || ry > listBot + 2.0f) continue;

                const bool hovered = (static_cast<int>(i) == sheetHoverIdx);
                if (item.selected || hovered) {
                    brMain->SetColor(item.selected ? selBg : pal.rowHover);
                    D2D1_ROUNDED_RECT rrr = D2D1::RoundedRect(
                        D2D1::RectF(sx1 + 6.0f, ry + 1.5f, rowRight, ry + kItemH - 1.5f), 8.0f, 8.0f);
                    rt->FillRoundedRectangle(&rrr, brMain);
                }

                // Number badge (22x22)
                const float nx1 = sx1 + 13.0f;
                const float ny1 = ry + (kItemH - 22.0f) * 0.5f;
                D2D1_ROUNDED_RECT numRr = D2D1::RoundedRect(D2D1::RectF(nx1, ny1, nx1 + 22.0f, ny1 + 22.0f), 6.0f, 6.0f);
                brMain->SetColor(item.selected ? pal.accentCpu : pal.segBg);
                rt->FillRoundedRectangle(&numRr, brMain);

                wchar_t numBuf[12]{};
                _snwprintf_s(numBuf, _countof(numBuf), _TRUNCATE, L"%u", static_cast<unsigned>(i + 1));
                D2D1_COLOR_F selNumFg = light ? Rgba(255, 255, 255, 1.0f) : Rgba(16, 20, 22, 1.0f);
                brAux->SetColor(item.selected ? selNumFg : pal.label);
                DrawTextFormatted(rt, numBuf, m_fmtFlyBadge, D2D1::RectF(nx1, ny1, nx1 + 22.0f, ny1 + 22.0f), brAux, true);

                // Badge pill width on line 1
                const float textLeft = nx1 + 30.0f;
                const float checkReserve = item.selected ? 24.0f : 8.0f;
                const float contentRight = rowRight - checkReserve;
                float badgeW = 0.0f;
                if (!item.badge.empty()) {
                    badgeW = std::max(28.0f, MeasureTextWidth(item.badge.c_str(), m_fmtFlyBadge, true) + 10.0f);
                }
                float titleW = MeasureTextWidth(item.title.c_str(), m_fmtFlySub, false);
                float maxTitleW = std::max(40.0f, contentRight - textLeft - (badgeW > 0.0f ? (badgeW + 6.0f) : 0.0f));
                float drawTitleW = std::min(titleW + 2.0f, maxTitleW);

                brMain->SetColor(pal.labelStrong);
                DrawTextFormatted(rt, item.title.c_str(), m_fmtFlySub,
                    D2D1::RectF(textLeft, ry + 4.0f, textLeft + drawTitleW, ry + 20.0f), brMain, false);

                if (badgeW > 0.0f) {
                    float bx1 = textLeft + drawTitleW + 5.0f;
                    float by1 = ry + 5.0f;
                    D2D1_ROUNDED_RECT bRr = D2D1::RoundedRect(D2D1::RectF(bx1, by1, bx1 + badgeW, by1 + 14.0f), 4.0f, 4.0f);
                    brMain->SetColor(pal.segBg);
                    rt->FillRoundedRectangle(&bRr, brMain);
                    brAux->SetColor(pal.label);
                    DrawTextFormatted(rt, item.badge.c_str(), m_fmtFlyBadge,
                        D2D1::RectF(bx1, by1 - 0.5f, bx1 + badgeW, by1 + 14.0f), brAux, true);
                }

                // Line 2: Resolution + DPI
                if (!item.subtitle.empty()) {
                    brAux->SetColor(pal.muted);
                    DrawTextFormatted(rt, item.subtitle.c_str(), m_fmtFlyTiny,
                        D2D1::RectF(textLeft, ry + 19.5f, contentRight, ry + 34.0f), brAux, true);
                }

                // Right checkmark when selected
                if (item.selected) {
                    brMain->SetColor(pal.accentCpu);
                    DrawMenuCheckIcon(rt, m_roundStroke, rowRight - 13.0f, ry + kItemH * 0.5f, brMain);
                }

                if (sheetInteractive) {
                    float hitTop = std::max(ry + 1.0f, listTop);
                    float hitBot = std::min(ry + kItemH - 1.0f, listBot);
                    if (hitBot > hitTop + 2.0f) {
                        outHitMap.sheetItemRects[i] = toHitRect(pageOffX, sx1 + 6.0f, hitTop, rowRight, hitBot);
                    }
                }
            }

            // Floating thin scrollbar thumb
            if (hasScroll) {
                const float sbPad = 5.0f;
                const float sbTrackH = std::max(20.0f, listH - sbPad * 2.0f);
                const float thumbH = std::clamp(sbTrackH * (listH / contentH), 22.0f, sbTrackH);
                const float thumbY = listTop + sbPad + (sbTrackH - thumbH) * (scrollY / maxScroll);
                D2D1_COLOR_F sbCol = pal.muted;
                sbCol.a = light ? 0.36f : 0.42f;
                brMain->SetColor(sbCol);
                D2D1_ROUNDED_RECT thumb = D2D1::RoundedRect(
                    D2D1::RectF(sx2 - 7.5f, thumbY, sx2 - 4.0f, thumbY + thumbH), 1.75f, 1.75f);
                rt->FillRoundedRectangle(&thumb, brMain);
            }

            rt->PopAxisAlignedClip();
        }
    }

    (void)hoverCtrl;
    (void)pressedCtrl;

    rt->PopAxisAlignedClip();
    rt->SetTransform(prevTransform);
}

bool RenderEngine::RenderFlyoutToWindow(
    HWND hwnd,
    POINT ptScreen,
    UINT dpi,
    const AppConfig& cfg,
    const SystemSnapshot& snap,
    const HistoryBuffer& history,
    const GoldQuote& gold,
    bool autoStartEnabled,
    const FlyoutDisplayOptions& displayOpts,
    const AnimatedMetrics& anim,
    const FlyoutAnimState& flyAnim,
    FlyoutControl hoverCtrl,
    FlyoutControl pressedCtrl,
    int sheetHoverIdx,
    FlyoutHitMap& outHitMap,
    bool chartsOnly) {
    const WidgetDimensions dim = FlyoutDimensions();
    float scale = static_cast<float>(dpi) / 96.0f;
    int wPx = std::max(1, static_cast<int>(std::lround(dim.widthDip * scale)));
    int hPx = std::max(1, static_cast<int>(std::lround(dim.heightDip * scale)));

    if (UsesDCompWindow(hwnd)) {
        SyncPopupWindowBounds(hwnd, ptScreen, wPx, hPx);
        // Union of both GPU layouts, CPU and network plots, including the
        // panel offset, stroke and antialiasing fringe. Repaint underneath too.
        const RECT charts{
            static_cast<LONG>(std::floor((padX + plots.left - 3) * scale)),
            static_cast<LONG>(std::floor((padTop + plots.top - 2) * scale)),
            static_cast<LONG>(std::ceil((padX + plots.right + 4) * scale)),
            static_cast<LONG>(std::ceil((padTop + plots.bottom + 3) * scale))
        };
        return RenderToDCompSurface(hwnd, wPx, hPx, dpi, [&](ID2D1RenderTarget* rt, ID2D1SolidColorBrush* brMain, ID2D1SolidColorBrush* brAux, bool) {
            DrawFlyoutContent(rt, brMain, brAux, dpi, cfg, snap, history, gold, autoStartEnabled, displayOpts, anim, flyAnim, hoverCtrl, pressedCtrl, sheetHoverIdx, outHitMap);
        }, chartsOnly && flyAnim.settingsSlide == 0.0f ? &charts : nullptr);
    }

    if (!EnsureWicTarget(m_flyoutTarget, wPx, hPx, dpi)) return false;

    ID2D1RenderTarget* rt = m_flyoutTarget.rt;
    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    DrawFlyoutContent(rt, m_flyoutTarget.brMain, m_flyoutTarget.brAux, dpi, cfg, snap, history, gold, autoStartEnabled, displayOpts, anim, flyAnim, hoverCtrl, pressedCtrl, sheetHoverIdx, outHitMap);
    if (FAILED(rt->EndDraw())) return false;
    return hwnd ? PresentWicToWindow(hwnd, ptScreen, m_flyoutTarget.bitmap, wPx, hPx) : true;
}
