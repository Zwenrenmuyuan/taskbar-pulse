#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "core/hardware_name/formatter.hpp"
#include "resource.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

using hardware_name::Device;
using hardware_name::Formatter;
using Names = std::vector<std::wstring>;

int main() {
    namespace fs = std::filesystem;
    const auto profile = fs::temp_directory_path() /
        (L"pulse_names_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()));
    const auto dir = profile / L".config" / L"taskbar-pulse";
    const auto file = dir / L"hardware_names.json";
    const auto backup = dir / L"hardware_names.json.v1.bak";
    assert(fs::create_directories(dir));
    assert(SetEnvironmentVariableW(L"USERPROFILE", profile.c_str()));

    auto defaults = Formatter::Load();
    assert(defaults.rulesVersion >= 2 && !fs::exists(file));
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
    const auto laptop = L"NVIDIA GeForce RTX 3060 Laptop GPU";
    assert(gpu(laptop) == Names({L"RTX 3060", L"3060"}));
    assert(gpu(L"NVIDIA GeForce RTX 3070 Ti  laptop  GPU ") == Names({L"RTX 3070 Ti", L"3070 Ti"}));
    assert(gpu(L"NVIDIA RTX A2000 Laptop GPU").front() == L"RTX A2000");
    assert(gpu(L"Custom 1234Laptop GPU").front() == L"Custom 1234Laptop GPU");
    assert(gpu(L"Custom 1234 Laptop GPU Pro").front() == L"Custom 1234 Laptop GPU Pro");
    assert(gpu(L"Laptop GPU").front() == L"Laptop GPU");
    assert(cpu(L"Custom 1234 Laptop GPU").front() == L"Custom 1234 Laptop GPU");
    assert(gpu(L"NVIDIA GeForce RTX 4070 Ti SUPER") == Names({L"RTX 4070 Ti SUPER", L"4070 Ti SUPER"}));
    assert(gpu(L"AMD Radeon RX 7900 XTX") == Names({L"Radeon RX 7900 XTX", L"RX 7900 XTX", L"7900 XTX"}));
    assert(gpu(L"AMD Radeon(TM) Graphics").front() == L"AMD Radeon");
    assert(cpu(L"  Unknown   Series  1234Z  ") == Names({L"Unknown Series 1234Z"}));
    assert(cpu(L"") == Names({L""}));

    auto fit = [&](const wchar_t* raw, size_t width) {
        return defaults.Fit(Device::Gpu, raw, [=](const auto& name) { return name.size() <= width; });
    };
    assert(fit(laptop, 8) == L"RTX 3060");
    assert(fit(laptop, 4) == L"3060");
    assert(fit(L"NVIDIA GeForce RTX 4070 Ti SUPER", 13) == L"4070 Ti SUPER");
    assert(fit(L"Custom A2400M Extended Graphics Adapter", 10) == L"A2400M");
    assert(fit(L"RTX 3060 Extended Graphics Adapter", 10) == L"3060");
    assert(fit(L"Very Long Graphics Series 7800 XT", 8) == L"…7800 XT");
    assert(fit(L"Some Graphics", 6) == L"…phics");

    auto write = [&](std::string_view json) {
        std::ofstream stream(file, std::ios::binary);
        stream << json;
        assert(stream.good());
    };
    auto read = [&](const fs::path& path) {
        std::ifstream stream(path, std::ios::binary);
        assert(stream.good());
        return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    auto sameRules = [](const Formatter& a, const Formatter& b) {
        return a.rulesVersion == b.rulesVersion && a.stripPrefixes == b.stripPrefixes &&
            a.stripGpuSuffixes == b.stripGpuSuffixes && a.cpu == b.cpu && a.gpu == b.gpu;
    };

    // A single override inherits the other families and the latest cleanup rules.
    const std::string sparse = R"({"gpu":[{"match":"rtx {model}","forms":["{model}"]}]})";
    write(sparse);
    auto rtx = Formatter::Load();
    assert(rtx.Candidates(Device::Gpu, laptop) == Names({L"3060"}));
    assert(rtx.Candidates(Device::Gpu, L"AMD Radeon(TM) Graphics") == gpu(L"AMD Radeon(TM) Graphics"));
    assert(rtx.cpu == defaults.cpu && rtx.gpu.size() == defaults.gpu.size());
    assert(read(file) == sparse && !fs::exists(backup));

    write(R"({
        "stripPrefixes":["ACME","amd"], "stripGpuSuffixes":["Adapter","Mobile Adapter"],
        "gpu":[{"match":"RTX 3060","forms":["Special"]},{"match":"Custom {model}","forms":["C {model}"]}]
    })");
    auto extra = Formatter::Load();
    assert(extra.Candidates(Device::Gpu, laptop) == Names({L"Special"}));
    assert(extra.Candidates(Device::Gpu, L"ACME Custom 50 Mobile Adapter") == Names({L"C 50"}));
    assert(extra.Candidates(Device::Gpu, L"NVIDIA GeForce RTX 4090").front() == L"RTX 4090");
    assert(extra.stripPrefixes.size() == defaults.stripPrefixes.size() + 1);

    write(R"({"remove":{"stripGpuSuffixes":["laptop gpu"],"gpu":["Radeon Graphics"]}})");
    auto omitted = Formatter::Load();
    assert(omitted.Candidates(Device::Gpu, laptop).front() == L"RTX 3060 Laptop GPU");
    assert(omitted.Candidates(Device::Gpu, L"AMD Radeon Graphics").front() == L"Radeon Graphics");
    assert(omitted.cpu == defaults.cpu);

    // No matching historical template. Keep the original file and use its explicit entries.
    const std::string local = R"({
        "schemaVersion":1,"rulesVersion":42,"stripPrefixes":["AMD"],
        "cpu":[{"match":"Ryzen {tier} {model}","forms":["锐龙{tier} {model}"]}],
        "gpu":[{"match":"Custom {model}","forms":["C {model}"]}]
    })";
    const auto unknown = "\xEF\xBB\xBF" + local;
    write(unknown);
    auto custom = Formatter::Load();
    assert(read(file) == unknown && !fs::exists(backup));
    assert(custom.Candidates(Device::Cpu, L"AMD Ryzen 9 9950X3D").front() == L"锐龙9 9950X3D");
    assert(custom.Candidates(Device::Gpu, L"Custom 50 XT").front() == L"C 50 XT");
    assert(custom.Candidates(Device::Gpu, L"Custom 50 Laptop GPU").front() == L"C 50");
    assert(custom.Candidates(Device::Gpu, laptop) == gpu(laptop));

    auto fallback = [&](std::string_view invalid) {
        write(invalid);
        assert(sameRules(Formatter::Load(), defaults));
        assert(read(file) == invalid && !fs::exists(backup));
    };
    fallback("{");
    fallback("{}");
    fallback(std::string(128 * 1024 + 1, ' '));
    fallback(std::string(local).replace(local.find(":1"), 2, ":2"));
    fallback(std::string(local).replace(local.find("C {model}"), 9, "C {bad}"));
    fallback(std::string(local).replace(local.find("C {model}"), 9, "C"));
    fallback(R"({"stripPrefixes":["Acme"],"stripGpuSuffixes":false})");
    fallback(R"({"stripGpuSuffixes":[""]})");
    fallback(R"({"stripPrefixes":["Acme"],"gpu":[{"match":"RTX {model}"}]})");
    fallback(R"({"stripPrefixes":["Acme"],"remove":{"gpu":false}})");

    // Migrate a real v1 template. No unchanged entries should pin future defaults.
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_HARDWARE_NAMES_V1), MAKEINTRESOURCEW(10));
    assert(resource);
    const std::string original(static_cast<const char*>(LockResource(LoadResource(nullptr, resource))),
                               SizeofResource(nullptr, resource));
    auto legacy = original;
    write(legacy);
    assert(sameRules(Formatter::Load(), defaults));
    assert(read(file) == "{}\n" && read(backup) == legacy);
    fs::remove(backup);

    auto replace = [&](std::string_view from, std::string_view to) {
        const auto pos = legacy.find(from);
        assert(pos != std::string::npos);
        legacy.replace(pos, from.size(), to);
    };
    // Moving a generic family ahead of its exceptions changes matching priority.
    const std::string family = R"({ "match": "Radeon {model}",   "forms": ["Radeon {model}", "{model}"] },)";
    replace(family, "");
    replace(R"("gpu": [)", R"("gpu": [)" + family);
    write(legacy);
    const auto reordered = Formatter::Load();
    assert(reordered.Candidates(Device::Gpu, L"AMD Radeon Graphics").front() == L"Radeon Graphics");
    assert(sameRules(reordered, Formatter::Load()));
    fs::remove(backup);

    legacy = original;
    replace(R"("AMD", "Intel")", R"("AMD", "ACME")");
    replace(R"("gpu": [)", R"("gpu": [{"match":"RTX 3080 Laptop GPU","forms":["3080M"]},)");
    replace(R"(["RTX {model}", "{model}"])", R"(["{model}"])");
    replace(R"("cpu": [)", R"("cpu": [{"match":"Chip {model}","forms":["芯\"\\{model}"]},)");
    replace(R"({ "match": "Radeon Graphics",  "forms": ["AMD Radeon", "Radeon"] },)", "");
    legacy.insert(0, "\xEF\xBB\xBF");
    write(legacy);
    auto migrated = Formatter::Load();
    assert(migrated.Candidates(Device::Gpu, laptop) == Names({L"3060"}));
    assert(migrated.Candidates(Device::Gpu, L"NVIDIA GeForce RTX 3080 Laptop GPU") == Names({L"3080M"}));
    assert(migrated.Candidates(Device::Gpu, L"AMD Radeon Graphics").front() == L"Radeon Graphics");
    assert(migrated.Candidates(Device::Cpu, L"ACME Chip 50").front() == L"芯\"\\50");
    assert(migrated.Candidates(Device::Cpu, L"Intel Core i7-12700").front() == L"Intel Core i7-12700");
    const auto saved = read(file);
    assert(read(backup) == legacy && saved.find("remove") != saved.npos);
    assert(saved.find("Ryzen") == saved.npos && saved.find("rulesVersion") == saved.npos);
    assert(sameRules(Formatter::Load(), migrated));
    assert(read(file) == saved && read(backup) == legacy);

    // Preserve an existing backup even when the user restores a complete file.
    write(legacy + "\n");
    assert(sameRules(Formatter::Load(), migrated));
    assert(read(file) == legacy + "\n" && read(backup) == legacy);
    fs::remove(backup);
    const auto temp = dir / L"hardware_names.json.tmp";
    std::ofstream(temp) << "occupied";
    assert(sameRules(Formatter::Load(), migrated));
    assert(read(file) == legacy + "\n" && !fs::exists(backup) && read(temp) == "occupied");
    fs::remove(temp);
    fs::remove(file);
    assert(sameRules(Formatter::Load(), defaults));
    fs::remove(dir);
    fs::remove(dir.parent_path());
    fs::remove(profile);
    std::puts("PASS: model fitting, sparse overrides, inheritance, v1 migration, backup and fallback");
}
