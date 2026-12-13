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
#include <d3d11_1.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "core/config.hpp"
#include "core/hardware_name/formatter.hpp"
#include "collectors/gold_price.hpp"
#include "collectors/sensors.hpp"
#include "render/animator.hpp"
#include "taskbar/taskbar_theme.hpp"
#include "taskbar/widget_layout.hpp"
#include <array>
#include <vector>

enum class MenuCheckStyle {
    None = 0,
    Check = 1,
    Radio = 2,
};

struct FluentMenuItem {
    UINT cmdId = 0;
    bool isSeparator = false;
    bool isDestructive = false;
    bool hasSubmenu = false;
    MenuCheckStyle checkStyle = MenuCheckStyle::None;
    bool checked = false;
    std::wstring label;
};

struct FluentMenuSpec {
    std::vector<FluentMenuItem> items;
    float cardWidthDip = 224.0f;
};

struct WidgetDimensions {
    float widthDip = 348.0f;
    float heightDip = 40.0f;
};

struct FlyoutDisplayItem {
    std::wstring deviceName;
    std::wstring title;
    std::wstring badge;
    std::wstring subtitle;
    bool isPrimary = false;
    bool selected = false;
};

struct FlyoutDisplayOptions {
    int count = 2; // 2..4 segmented choices
    int activeIndex = 0;
    bool usesSheet = false; // true when 4+ monitors -> 3rd segment opens bottom modal sheet
    std::wstring labels[4] = { L"全部", L"主屏", L"", L"" };
    std::vector<FlyoutDisplayItem> items;
};

class RenderEngine {
public:
    RenderEngine();
    ~RenderEngine();

    RenderEngine(const RenderEngine&) = delete;
    RenderEngine& operator=(const RenderEngine&) = delete;

    bool Initialize();
    bool HasDComp() const { return m_dcompDevice != nullptr; }

    bool RenderWidgetToWindow(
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
        bool barsOnly = false);

    bool RenderFlyoutToWindow(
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
        bool chartsOnly = false);

    static WidgetDimensions FlyoutDimensions() { return { 352.0f, 384.0f }; }
    static constexpr float MenuPadX() { return 8.0f; }
    static constexpr float MenuPadTop() { return 6.0f; }
    static constexpr float MenuPadBottom() { return 10.0f; }
    static constexpr float MenuRowHeightDip() { return 27.0f; }
    static WidgetDimensions MeasureMenu(const FluentMenuSpec& spec);
    static float MenuRowTopDip(const FluentMenuSpec& spec, int index);

    bool RenderMenuToWindow(
        HWND hwnd,
        POINT ptWindowScreen,
        UINT dpi,
        const AppConfig& cfg,
        const FluentMenuSpec& spec,
        int hoverIndex,
        int openSubIndex,
        const MenuAnimState& menuAnim,
        bool isSubmenuSurface,
        std::vector<RECT>& outItemRectsPx);

    bool AnimateWindowVisual(HWND hwnd, UINT dpi, const PopupMotionSpec& spec);
    bool ResetWindowVisual(HWND hwnd);
    void ResetWidgetTarget(HWND hwnd = nullptr);
    void ReleaseFlyoutResources();
    float MeasureMenuLabelWidth(const wchar_t* text) const;

    IWICBitmap* WidgetBitmap() const { return m_widgetTarget.bitmap; }
    IWICBitmap* FlyoutBitmap() const { return m_flyoutTarget.bitmap; }
    IWICBitmap* MenuBitmap() const { return m_menuTarget.bitmap; }
    IWICBitmap* SubmenuBitmap() const { return m_submenuTarget.bitmap; }

private:
    struct WicTarget {
        IWICBitmap* bitmap = nullptr;
        ID2D1RenderTarget* rt = nullptr;
        ID2D1SolidColorBrush* brMain = nullptr;
        ID2D1SolidColorBrush* brAux = nullptr;
        int width = 0;
        int height = 0;
    };

    struct DCompTargetEntry {
        HWND hwnd = nullptr;
        IDCompositionTarget* target = nullptr;
        IDCompositionVisual* visual = nullptr;
        IDCompositionSurface* surface = nullptr;
        IDCompositionEffectGroup* effectGroup = nullptr;
        IDCompositionTranslateTransform* translate = nullptr;
        IDCompositionScaleTransform* scale = nullptr;
        IDCompositionTransform* transformGroup = nullptr;
        int width = 0;
        int height = 0;
    };

    bool EnsureWicTarget(WicTarget& target, int widthPx, int heightPx, UINT dpi);
    void ReleaseWicTarget(WicTarget& target);
    bool EnsureDCompDevice();
    void ResetDCompDevice();
    void ReleaseDCompTargetEntry(DCompTargetEntry& entry);
    DCompTargetEntry* FindDCompEntry(HWND hwnd);
    DCompTargetEntry* EnsureDCompSurface(HWND hwnd, int widthPx, int heightPx);
    bool UsesDCompWindow(HWND hwnd) const;
    void SyncPopupWindowBounds(HWND hwnd, POINT ptScreen, int widthPx, int heightPx);

    template <typename DrawFn>
    bool RenderToDCompSurface(HWND hwnd, int widthPx, int heightPx, UINT dpi, DrawFn&& drawFn,
        const RECT* dirty = nullptr);

    void DrawWidgetContent(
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
        bool barsOnly);

    void DrawFlyoutContent(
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
        FlyoutHitMap& outHitMap);

    void DrawMenuContent(
        ID2D1RenderTarget* rt,
        ID2D1SolidColorBrush* brMain,
        ID2D1SolidColorBrush* brAux,
        UINT dpi,
        const AppConfig& cfg,
        const FluentMenuSpec& spec,
        int hoverIndex,
        int openSubIndex,
        const MenuAnimState& menuAnim,
        std::vector<RECT>& outItemRectsPx);

    void DrawTextFormatted(
        ID2D1RenderTarget* rt,
        const wchar_t* text,
        IDWriteTextFormat* fmt,
        const D2D1_RECT_F& rect,
        ID2D1Brush* brush,
        bool tabularFigures);
    float MeasureTextWidth(
        const wchar_t* text,
        IDWriteTextFormat* fmt,
        bool tabularFigures);

    struct ModelLabel {
        std::wstring raw;
        std::wstring display;
    };
    hardware_name::Formatter m_names;
    std::array<ModelLabel, 3> m_models; // CPU, primary GPU, integrated GPU

    struct TextLayout {
        std::wstring text;
        IDWriteTextFormat* format = nullptr;
        float width = 0, height = 0;
        DWRITE_TEXT_ALIGNMENT alignment{};
        bool tabular = false, trim = false;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
    };
    IDWriteTextLayout* GetLayout(const wchar_t* text, IDWriteTextFormat* fmt,
        float width, float height, bool tabular, bool trim);
    // Bounded even when the numeric readouts change on every sample.
    std::array<TextLayout, 128> m_layouts{};
    size_t m_nextLayout = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_flyoutBackground;
    UINT m_backgroundDpi = 0;
    bool m_backgroundLight = false;

    ID2D1Factory1* m_d2dFactory = nullptr;
    IDWriteFactory* m_dwFactory = nullptr;
    IWICImagingFactory* m_wicFactory = nullptr;
    IDWriteTypography* m_tabularTypo = nullptr;
    ID2D1StrokeStyle* m_roundStroke = nullptr;
    ID2D1PathGeometry* m_goldFaces[5]{};

    IDWriteTextFormat* m_fmtLabel = nullptr;
    IDWriteTextFormat* m_fmtValue = nullptr;
    IDWriteTextFormat* m_fmtMinLabel = nullptr;
    IDWriteTextFormat* m_fmtMinValue = nullptr;
    IDWriteTextFormat* m_fmtMinSub = nullptr;
    IDWriteTextFormat* m_fmtMinSubVal = nullptr;
    IDWriteTextFormat* m_fmtMenuText = nullptr;
    IDWriteTextFormat* m_fmtFlyTitle = nullptr;
    IDWriteTextFormat* m_fmtFlySub = nullptr;
    IDWriteTextFormat* m_fmtFlyTiny = nullptr;
    IDWriteTextFormat* m_fmtFlyCardLabel = nullptr;
    IDWriteTextFormat* m_fmtFlyCardBig = nullptr;
    IDWriteTextFormat* m_fmtFlyUnit = nullptr;
    IDWriteTextFormat* m_fmtFlyBadge = nullptr;
    IDWriteTextFormat* m_fmtFlyBtn = nullptr;

    ID3D11Device* m_d3dDevice = nullptr;
    ID2D1Device* m_d2dDevice = nullptr;
    ID2D1DeviceContext* m_d2dDc = nullptr;
    ID2D1SolidColorBrush* m_dcompBrMain = nullptr;
    ID2D1SolidColorBrush* m_dcompBrAux = nullptr;
    IDCompositionDevice* m_dcompDevice = nullptr;
    std::vector<DCompTargetEntry> m_dcompTargets;

    WicTarget m_widgetTarget{};
    WicTarget m_flyoutTarget{};
    WicTarget m_menuTarget{};
    WicTarget m_submenuTarget{};
};

template <typename DrawFn>
bool RenderEngine::RenderToDCompSurface(HWND hwnd, int widthPx, int heightPx, UINT dpi, DrawFn&& drawFn,
    const RECT* dirty) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        // The first draw after creation, resize or device loss must cover the whole surface.
        if (dirty) {
            auto* prev = FindDCompEntry(hwnd);
            if (!prev || !prev->surface || prev->width != widthPx || prev->height != heightPx) dirty = nullptr;
        }
        DCompTargetEntry* entry = EnsureDCompSurface(hwnd, widthPx, heightPx);
        if (!entry || !entry->surface || !m_dcompBrMain || !m_dcompBrAux) {
            ResetDCompDevice();
            continue;
        }

        IDXGISurface* dxgiSurf = nullptr;
        POINT offset{};
        HRESULT hr = entry->surface->BeginDraw(dirty, IID_PPV_ARGS(&dxgiSurf), &offset);
        if (FAILED(hr) || !dxgiSurf) {
            if (dxgiSurf) dxgiSurf->Release();
            ResetDCompDevice();
            continue;
        }

        // Keep the D2D target in 1:1 physical pixels (96 DPI) and compose DPI scale +
        // integer atlas offset in a single world matrix. Using SetDpi(dpi) with a DIP
        // Translation(offset / scale) shifts DirectWrite pixel-snapping by +/-1px
        // whenever DirectComposition rotates atlas slots at 125%/150%/175% DPI.
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        ID2D1Bitmap1* d2dBmp = nullptr;
        hr = m_d2dDc->CreateBitmapFromDxgiSurface(dxgiSurf, &bp, &d2dBmp);
        if (FAILED(hr) || !d2dBmp) {
            if (d2dBmp) d2dBmp->Release();
            dxgiSurf->Release();
            entry->surface->EndDraw();
            ResetDCompDevice();
            continue;
        }

        m_d2dDc->SetTarget(d2dBmp);
        m_d2dDc->SetDpi(96.0f, 96.0f);
        m_d2dDc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

        const float scale = static_cast<float>(dpi ? dpi : 96u) / 96.0f;
        const RECT area = dirty ? *dirty : RECT{0, 0, widthPx, heightPx};
        // BeginDraw returns the atlas location of the update's top-left pixel.
        const float pxX = static_cast<float>(offset.x - area.left);
        const float pxY = static_cast<float>(offset.y - area.top);

        m_d2dDc->BeginDraw();
        m_d2dDc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_d2dDc->PushAxisAlignedClip(
            D2D1::RectF(pxX + area.left, pxY + area.top, pxX + area.right, pxY + area.bottom),
            D2D1_ANTIALIAS_MODE_ALIASED);
        m_d2dDc->Clear(D2D1::ColorF(0, 0, 0, 0));
        m_d2dDc->SetTransform(
            D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(pxX, pxY));

        // Tell the painter the actual update type after any resize/device retry.
        drawFn(m_d2dDc, m_dcompBrMain, m_dcompBrAux, dirty != nullptr);

        m_d2dDc->SetTransform(D2D1::Matrix3x2F::Identity());
        m_d2dDc->PopAxisAlignedClip();
        HRESULT hrEnd = m_d2dDc->EndDraw();
        m_d2dDc->SetTarget(nullptr);

        d2dBmp->Release();
        dxgiSurf->Release();

        HRESULT hrSurfEnd = entry->surface->EndDraw();
        HRESULT hrCommit = m_dcompDevice->Commit();

        if (SUCCEEDED(hrEnd) && SUCCEEDED(hrSurfEnd) && SUCCEEDED(hrCommit)) {
            return true;
        }
        ResetDCompDevice();
    }
    return false;
}
