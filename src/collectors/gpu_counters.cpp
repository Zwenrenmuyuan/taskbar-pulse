#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "collectors/gpu_counters.hpp"
#include <pdhmsg.h>
#include <dxgi1_4.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cwchar>
#include <map>
#include <string_view>

#if __has_include(<d3dkmthk.h>)
#include <d3dkmthk.h>
#else
// LLVM-MinGW ships the GDI imports without the Windows SDK's d3dkmthk.h.
// Only the x64 adapter performance query is needed here.
constexpr UINT KMTQAITYPE_ADAPTERPERFDATA = 62;
struct D3DKMT_OPENADAPTERFROMLUID { LUID AdapterLuid; UINT hAdapter; };
struct D3DKMT_CLOSEADAPTER { UINT hAdapter; };
struct D3DKMT_QUERYADAPTERINFO {
    UINT hAdapter, Type;
    void* pPrivateDriverData;
    UINT PrivateDriverDataSize;
};
struct D3DKMT_ADAPTER_PERFDATA {
    UINT PhysicalAdapterIndex;
    UINT64 MemoryFrequency, MaxMemoryFrequency, MaxMemoryFrequencyOC, MemoryBandwidth, PCIEBandwidth;
    ULONG FanRPM, Power, Temperature;
    UCHAR PowerStateOverride;
};
static_assert(sizeof(D3DKMT_QUERYADAPTERINFO) == 24 && sizeof(D3DKMT_ADAPTER_PERFDATA) == 64);
static_assert(offsetof(D3DKMT_ADAPTER_PERFDATA, Temperature) == 56);
#endif

namespace {
using Microsoft::WRL::ComPtr;
constexpr double kGiB = 1024.0 * 1024 * 1024;

bool SameKey(std::wstring_view a, std::wstring_view b) {
    return !a.empty() && a.size() == b.size() && _wcsnicmp(a.data(), b.data(), a.size()) == 0;
}

bool IsIntegrated(IDXGIAdapter1* adapter) {
    // A fixed VRAM threshold would misclassify iGPUs with large UMA reservations.
    ComPtr<ID3D12Device> device;
    D3D12_FEATURE_DATA_ARCHITECTURE1 arch{};
    return SUCCEEDED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))) &&
        SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE1, &arch, sizeof(arch))) && arch.UMA;
}

void ReadTemperature(LUID luid, GpuMetrics& card) {
    // Resolve all three from GDI32 explicitly. Some MinGW import libraries
    // also advertise the query and close functions under DXGI.
    static const HMODULE gdi = GetModuleHandleW(L"gdi32.dll");
    if (!gdi) return;
    using Open = LONG (WINAPI*)(D3DKMT_OPENADAPTERFROMLUID*);
    using Query = LONG (WINAPI*)(const D3DKMT_QUERYADAPTERINFO*);
    using Close = LONG (WINAPI*)(const D3DKMT_CLOSEADAPTER*);
    static const auto openAdapter = reinterpret_cast<Open>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid"));
    static const auto queryAdapter = reinterpret_cast<Query>(GetProcAddress(gdi, "D3DKMTQueryAdapterInfo"));
    static const auto closeAdapter = reinterpret_cast<Close>(GetProcAddress(gdi, "D3DKMTCloseAdapter"));
    if (!openAdapter || !queryAdapter || !closeAdapter) return;

    D3DKMT_OPENADAPTERFROMLUID adapter{luid, 0};
    if (openAdapter(&adapter) < 0) return;

    D3DKMT_ADAPTER_PERFDATA perf{}; // Physical adapter 0, matching the counter key.
    D3DKMT_QUERYADAPTERINFO query{adapter.hAdapter, KMTQAITYPE_ADAPTERPERFDATA, &perf, sizeof(perf)};
    const LONG status = queryAdapter(&query);
    D3DKMT_CLOSEADAPTER close{adapter.hAdapter};
    closeAdapter(&close);

    // WDDM reports tenths of a degree. Some drivers succeed with an empty reading.
    if (status < 0 || !perf.Temperature || perf.Temperature > 1500) return;
    card.tempC = perf.Temperature / 10.0;
    card.hasTemp = true;
}
} // namespace

GpuCounters::~GpuCounters() {
    if (m_query) PdhCloseQuery(m_query);
}

template<class F>
void GpuCounters::Read(PDH_HCOUNTER counter, F consume) {
    if (!counter) return;
    DWORD bytes = 0, count = 0;
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, nullptr) !=
        static_cast<PDH_STATUS>(PDH_MORE_DATA)) return;
    m_buffer.resize((bytes + sizeof(m_buffer[0]) - 1) / sizeof(m_buffer[0]));
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &bytes, &count, m_buffer.data()) != ERROR_SUCCESS) return;
    for (DWORD i = 0; i < count; ++i) {
        const auto& item = m_buffer[i];
        const auto& v = item.FmtValue;
        if (item.szName && (v.CStatus == PDH_CSTATUS_VALID_DATA || v.CStatus == PDH_CSTATUS_NEW_DATA) &&
            std::isfinite(v.doubleValue) && v.doubleValue >= 0) {
            consume(std::wstring_view(item.szName), v.doubleValue);
        }
    }
}

void GpuCounters::Initialize(bool nvidiaReady, const std::wstring& nvidiaName) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;

    std::vector<std::wstring> measured;
    if (PdhOpenQueryW(nullptr, 0, &m_query) == ERROR_SUCCESS) {
        PdhAddEnglishCounterW(m_query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &m_dedicated);
        PdhAddEnglishCounterW(m_query, L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &m_shared);
        PdhCollectQueryData(m_query);
        Read(m_shared ? m_shared : m_dedicated, [&](std::wstring_view key, double) {
            measured.emplace_back(key);
        });
    }

    int best = -1;
    for (UINT i = 0; ; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter))) break;
        DXGI_ADAPTER_DESC1 d{};
        if (FAILED(adapter->GetDesc1(&d)) ||
            (d.Flags & (DXGI_ADAPTER_FLAG_SOFTWARE | DXGI_ADAPTER_FLAG_REMOTE))) continue;

        wchar_t key[64]{};
        swprintf_s(key, L"luid_0x%08x_0x%08x_phys_0", static_cast<UINT>(d.AdapterLuid.HighPart), d.AdapterLuid.LowPart);
        Adapter a{key, d.Description, d.DedicatedVideoMemory / kGiB, d.AdapterLuid};
        bool hasCounters = std::any_of(measured.begin(), measured.end(),
            [&](const auto& name) { return SameKey(name, a.key); });
        if (!measured.empty() && !hasCounters) continue;
        if (d.VendorId != 0x10de && IsIntegrated(adapter.Get())) {
            if (m_integrated.key.empty() || a.capacityGb > m_integrated.capacityGb) m_integrated = a;
            continue;
        }
        if (nvidiaReady && d.VendorId != 0x10de) continue;
        const int rank = (!nvidiaName.empty() && a.name.find(nvidiaName) != std::wstring::npos) ? 1 : 0;
        if (rank > best || (rank == best && a.capacityGb > m_primary.capacityGb)) {
            m_primary = a;
            best = rank;
        }
    }
    if (!nvidiaReady && m_primary.key.empty()) {
        m_primary = std::move(m_integrated);
        m_integrated = {};
    }

    if (m_query && (!nvidiaReady || !m_integrated.key.empty())) {
        PdhAddEnglishCounterW(m_query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &m_engine);
        PdhCollectQueryData(m_query);
    }
}

void GpuCounters::Poll(SystemSnapshot& out) {
    GpuMetrics* cards[] = {&out.gpu, &out.igpu};
    const Adapter* adapters[] = {&m_primary, &m_integrated};
    for (int i = 0; i < 2; ++i) {
        if (cards[i]->name.empty()) cards[i]->name = adapters[i]->name;
        if (!cards[i]->hasVram) cards[i]->vramTotalGb = adapters[i]->capacityGb;
        if (!cards[i]->hasTemp && !adapters[i]->key.empty()) ReadTemperature(adapters[i]->luid, *cards[i]);
    }
    if (!m_query || PdhCollectQueryData(m_query) != ERROR_SUCCESS) return;
    Read(m_shared, [&](std::wstring_view name, double bytes) {
        for (int i = 0; i < 2; ++i) {
            if (!SameKey(name, adapters[i]->key)) continue;
            cards[i]->sharedBytes = static_cast<uint64_t>(bytes);
            cards[i]->hasShared = true;
        }
    });
    Read(m_dedicated, [&](std::wstring_view name, double bytes) {
        for (int i = 0; i < 2; ++i) {
            auto& card = *cards[i];
            if (!SameKey(name, adapters[i]->key) || card.hasVram || card.vramTotalGb <= 0) continue;
            card.vramUsedGb = bytes / kGiB;
            card.vramPercent = std::clamp(100 * card.vramUsedGb / card.vramTotalGb, 0.0, 100.0);
            card.hasVram = true;
        }
    });

    // Sum process shares of the same physical engine, then take the busiest
    // engine. A zero reading is meaningful; no usable sample is not zero.
    std::map<std::wstring_view, double> loads[2];
    Read(m_engine, [&](std::wstring_view name, double pct) {
        size_t pos = name.find(L"luid_");
        if (pos == name.npos) return;
        name.remove_prefix(pos);
        for (int i = 0; i < 2; ++i) {
            const auto& key = adapters[i]->key;
            if (cards[i]->hasUsage || !SameKey(name.substr(0, key.size()), key)) continue;
            auto suffix = name.substr(key.size());
            if (suffix.starts_with(L"_eng_")) loads[i][suffix.substr(0, suffix.find(L"_engtype_"))] += pct;
        }
    });
    for (int i = 0; i < 2; ++i) {
        for (const auto& [key, pct] : loads[i]) {
            cards[i]->percent = std::clamp(std::max(cards[i]->percent, pct), 0.0, 100.0);
            cards[i]->hasUsage = true;
        }
    }
}
