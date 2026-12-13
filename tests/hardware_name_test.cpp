#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "core/hardware_name/formatter.hpp"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>

using hardware_name::Device;
using hardware_name::Formatter;
using Names = std::vector<std::wstring>;

int main() {
    namespace fs = std::filesystem;
    const auto profile = fs::temp_directory_path() /
        (L"pulse_names_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()));
    const auto dir = profile / L".config" / L"taskbar-pulse";
    const auto file = dir / L"hardware_names.json";
    assert(fs::create_directories(dir));
    assert(SetEnvironmentVariableW(L"USERPROFILE", profile.c_str()));

    auto defaults = Formatter::Load();
    assert(defaults.rulesVersion > 0);
    auto cpu = [&](const wchar_t* raw) { return defaults.Candidates(Device::Cpu, raw); };
    auto gpu = [&](const wchar_t* raw) { return defaults.Candidates(Device::Gpu, raw); };
    assert(cpu(L"  AMD Ryzen 9 9950X3D 16-Core Processor  ") ==
        Names({L"Ryzen 9 9950X3D", L"R9 9950X3D", L"9950X3D"}));
    assert(cpu(L"AMD Ryzen 7 5700G with Radeon Graphics")[1] == L"R7 5700G");
    assert(cpu(L"Ryzen AI 9 HX 370")[1] == L"AI 9 HX 370");
    assert(cpu(L"14th Gen Intel(R) Core(TM) i9-14900K CPU @ 3.20GHz") ==
        Names({L"Core i9-14900K", L"i9-14900K", L"14900K"}));
    assert(cpu(L"Intel® Core™ Ultra 9 285K") ==
        Names({L"Core Ultra 9 285K", L"Ultra 9 285K", L"285K"}));
    assert(gpu(L"NVIDIA GeForce RTX 4070 Ti SUPER") == Names({L"RTX 4070 Ti SUPER", L"4070 Ti SUPER"}));
    assert(gpu(L"AMD Radeon RX 7900 XTX") == Names({L"Radeon RX 7900 XTX", L"RX 7900 XTX", L"7900 XTX"}));
    assert(gpu(L"AMD Radeon(TM) Graphics").front() == L"AMD Radeon");
    assert(cpu(L"  Unknown   Series  1234Z  ") == Names({L"Unknown Series 1234Z"}));
    assert(cpu(L"") == Names({L""}));

    auto write = [&](std::string_view json) {
        std::ofstream stream(file, std::ios::binary);
        stream << json;
        assert(stream.good());
    };
    const std::string local = R"({
        "schemaVersion":1,"rulesVersion":42,"stripPrefixes":["AMD"],
        "cpu":[{"match":"Ryzen {tier} {model}","forms":["锐龙{tier} {model}"]}],
        "gpu":[{"match":"Custom {model}","forms":["C {model}"]}]
    })";
    write("\xEF\xBB\xBF" + local);
    auto custom = Formatter::Load();
    assert(custom.rulesVersion == 42);
    assert(custom.Candidates(Device::Cpu, L"AMD Ryzen 9 9950X3D").front() == L"锐龙9 9950X3D");
    assert(custom.Candidates(Device::Gpu, L"Custom 50 XT").front() == L"C 50 XT");

    auto fallback = [&](std::string_view invalid) {
        write(invalid);
        const auto rules = Formatter::Load();
        assert(rules.rulesVersion == defaults.rulesVersion);
        assert(rules.Candidates(Device::Cpu, L"AMD Ryzen 9 9950X3D") == cpu(L"AMD Ryzen 9 9950X3D"));
    };
    fallback("{");
    fallback("{}");
    fallback(std::string(128 * 1024 + 1, ' '));
    fallback(std::string(local).replace(local.find(":1"), 2, ":2"));
    fallback(std::string(local).replace(local.find("C {model}"), 9, "C {bad}"));
    fallback(std::string(local).replace(local.find("C {model}"), 9, "C"));
    assert(custom.Candidates(Device::Gpu, L"Custom 50 XT").front() == L"C 50 XT");
    fs::remove(file);
    fs::remove(dir);
    fs::remove(dir.parent_path());
    fs::remove(profile);
    std::puts("PASS: embedded hardware names, model suffixes, local rules and fallback");
}
