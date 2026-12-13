#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace hardware_name {

enum class Device { Cpu, Gpu };

struct Rule {
    std::wstring match;
    std::vector<std::wstring> forms;

    bool Valid() const;
    bool operator==(const Rule&) const = default;
};

struct Formatter {
    unsigned rulesVersion = 0;
    std::vector<std::wstring> stripPrefixes;
    std::vector<std::wstring> stripGpuSuffixes;
    std::vector<Rule> cpu, gpu;

    // Apply local overrides to the embedded defaults at startup.
    static Formatter Load();
    std::vector<std::wstring> Candidates(Device device, std::wstring_view raw) const;
    std::wstring Fit(Device device, std::wstring_view raw,
                     const std::function<bool(const std::wstring&)>& fits) const;
};

} // namespace hardware_name
