#pragma once

#include "collectors/sensors.hpp"
#include <windows.h>
#include <pdh.h>
#include <vector>

// Windows GPU counters are per adapter (memory) or per process and engine
// (usage). Match their LUIDs to DXGI; display names are not unique.
class GpuCounters {
public:
    GpuCounters() = default;
    ~GpuCounters();
    GpuCounters(const GpuCounters&) = delete;
    GpuCounters& operator=(const GpuCounters&) = delete;

    void Initialize(bool nvidiaReady, const std::wstring& nvidiaName);
    void Poll(SystemSnapshot& out);

private:
    struct Adapter {
        std::wstring key;
        std::wstring name;
        double capacityGb = 0;
        LUID luid{};
    };

    PDH_HQUERY m_query = nullptr;
    PDH_HCOUNTER m_dedicated = nullptr;
    PDH_HCOUNTER m_shared = nullptr;
    PDH_HCOUNTER m_engine = nullptr;
    std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> m_buffer;
    Adapter m_primary;
    Adapter m_integrated;

    template<class F> void Read(PDH_HCOUNTER counter, F consume);
};
