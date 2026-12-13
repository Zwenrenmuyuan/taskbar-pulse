#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace hardware_name {

enum class Device { Cpu, Gpu };

struct Rule {
    std::wstring match;
    std::vector<std::wstring> forms;

    bool Valid() const;
};

struct Formatter {
    unsigned rulesVersion = 0;
    std::vector<std::wstring> stripPrefixes;
    std::vector<Rule> cpu, gpu;

    // Load one complete ruleset, preferring the file beside config.ini.
    static Formatter Load();
    std::vector<std::wstring> Candidates(Device device, std::wstring_view raw) const;
};

} // namespace hardware_name
