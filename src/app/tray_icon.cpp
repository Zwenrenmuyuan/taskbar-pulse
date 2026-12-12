#include "app/tray_icon.hpp"
#include <shellapi.h>
#include <cstdio>
#include <cwchar>

namespace {

void CALLBACK TrayModifyWorker(PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
    auto* state = static_cast<TrayAsyncState*>(context);
    for (;;) {
        NOTIFYICONDATAW nid{};
        bool haveWork = false;
        AcquireSRWLockExclusive(&state->lock);
        if (!state->shutdown && state->hasPending) {
            nid = state->pendingNid;
            state->hasPending = false;
            haveWork = true;
        }
        ReleaseSRWLockExclusive(&state->lock);

        if (!haveWork) break;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

void EnsureTrayAsyncWork(TrayAsyncState& state) {
    if (!state.work) {
        state.work = CreateThreadpoolWork(&TrayModifyWorker, &state, nullptr);
    }
}

} // namespace

void UpdateTrayIcon(AppState* app, bool add) {
    if (!app->hwndHost) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = app->hwndHost;
    nid.uID = kTrayUid;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kMsgTray;
    nid.hIcon = app->hIcon;

    const auto& snap = app->snap;
    _snwprintf_s(nid.szTip, _countof(nid.szTip), _TRUNCATE,
        L"系统状态栏监控\nCPU %.1f%% · 内存 %.1f GB", snap.cpuPercent, snap.ramUsedGb);
    auto appendGpu = [&](const wchar_t* label, const GpuMetrics& card) {
        wchar_t usage[16] = L"--", temp[16]{};
        if (card.hasUsage) _snwprintf_s(usage, _countof(usage), _TRUNCATE, L"%.0f%%", card.percent);
        if (card.hasTemp) _snwprintf_s(temp, _countof(temp), _TRUNCATE, L" %.0f°C", card.tempC);
        size_t len = wcslen(nid.szTip);
        _snwprintf_s(nid.szTip + len, _countof(nid.szTip) - len, _TRUNCATE,
            L"%ls %ls%ls", label, usage, temp);
    };
    if (snap.HasDualGpu()) {
        appendGpu(L"\n独显", snap.gpu);
        appendGpu(L" · 核显", snap.igpu);
    } else if (snap.gpu.hasUsage || snap.gpu.hasTemp) {
        appendGpu(L"\nGPU", snap.gpu);
    }

    if (app->cfg.showGoldPrice) {
        GoldQuote gold = app->goldPrice.Snapshot();
        size_t tipLen = wcslen(nid.szTip);
        if (gold.cnyPerGram > 0.0) {
            _snwprintf_s(nid.szTip + tipLen, _countof(nid.szTip) - tipLen, _TRUNCATE,
                L"\n国际黄金 %.2f 元/克%ls\n报价时间 %02u-%02u %02u:%02u:%02u",
                gold.cnyPerGram, gold.fetchSucceeded ? L"" : L"（未更新）",
                gold.updatedLocal.wMonth, gold.updatedLocal.wDay,
                gold.updatedLocal.wHour, gold.updatedLocal.wMinute, gold.updatedLocal.wSecond);
        } else {
            wcscat_s(nid.szTip, L"\n国际金价：暂无报价");
        }
    }

    if (add) {
        EnsureTrayAsyncWork(app->trayAsync);
        AcquireSRWLockExclusive(&app->trayAsync.lock);
        app->trayAsync.shutdown = false;
        app->trayAsync.hasPending = false;
        app->trayAsync.lastTip = nid.szTip;
        ReleaseSRWLockExclusive(&app->trayAsync.lock);

        app->trayAdded = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
        if (app->trayAdded) {
            nid.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &nid);
        }
    } else if (app->trayAdded) {
        if (app->trayAsync.lastTip == nid.szTip) return;
        app->trayAsync.lastTip = nid.szTip;

        EnsureTrayAsyncWork(app->trayAsync);
        if (app->trayAsync.work) {
            AcquireSRWLockExclusive(&app->trayAsync.lock);
            app->trayAsync.pendingNid = nid;
            app->trayAsync.hasPending = true;
            ReleaseSRWLockExclusive(&app->trayAsync.lock);
            SubmitThreadpoolWork(app->trayAsync.work);
        } else {
            Shell_NotifyIconW(NIM_MODIFY, &nid);
        }
    }
}

void RemoveTrayIcon(AppState* app) {
    if (!app) return;
    if (app->trayAsync.work) {
        AcquireSRWLockExclusive(&app->trayAsync.lock);
        app->trayAsync.shutdown = true;
        app->trayAsync.hasPending = false;
        ReleaseSRWLockExclusive(&app->trayAsync.lock);

        WaitForThreadpoolWorkCallbacks(app->trayAsync.work, TRUE);
        CloseThreadpoolWork(app->trayAsync.work);
        app->trayAsync.work = nullptr;
    }
    if (!app->trayAdded || !app->hwndHost) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = app->hwndHost;
    nid.uID = kTrayUid;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    app->trayAdded = false;
}
