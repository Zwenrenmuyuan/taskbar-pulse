#include "core/hardware_name/overrides.hpp"
#include <algorithm>
#include <cwchar>

namespace hardware_name {
namespace {
using Strings = std::vector<std::wstring>;

const std::wstring& Key(const std::wstring& text) { return text; }
const std::wstring& Key(const Rule& rule) { return rule.match; }

template<class T>
bool Contains(const std::vector<T>& items, const std::wstring& key) {
    return std::any_of(items.begin(), items.end(), [&](const T& item) {
        return _wcsicmp(Key(item).c_str(), key.c_str()) == 0;
    });
}

template<class T>
void Merge(std::vector<T>& defaults, const std::vector<T>& user, const Strings& removed) {
    if (user.empty() && removed.empty()) return;
    std::erase_if(defaults, [&](const T& item) {
        return Contains(user, Key(item)) || Contains(removed, Key(item));
    });
    // First match wins. A more specific local rule can precede a broad built-in rule.
    defaults.insert(defaults.begin(), user.begin(), user.end());
}

template<class T>
void Difference(std::vector<T>& user, const std::vector<T>& original, Strings& removed) {
    for (const auto& item : original) {
        if (!Contains(user, Key(item))) removed.push_back(Key(item));
    }
    // Walk backwards so a rule moved ahead of a formerly higher-priority rule
    // is kept as an explicit override, even if its display forms are unchanged.
    auto limit = original.end();
    for (auto it = user.end(); it != user.begin();) {
        --it;
        const auto same = std::find(original.begin(), limit, *it);
        if (same == limit) continue;
        limit = same;
        it = user.erase(it);
    }
}

// ReadText already excludes control characters in every user-supplied string.
std::wstring Json(const std::wstring& text) {
    std::wstring out = L"\"";
    for (wchar_t ch : text) {
        if (ch == L'"' || ch == L'\\') out += L'\\';
        out += ch;
    }
    return out + L'"';
}

std::wstring Json(const Strings& list) {
    std::wstring out = L"[";
    for (const auto& item : list) {
        if (out.size() > 1) out += L", ";
        out += Json(item);
    }
    return out + L"]";
}

std::wstring Json(const std::vector<Rule>& rules) {
    std::wstring out = L"[";
    for (const auto& rule : rules) {
        if (out.size() > 1) out += L",";
        out += L"\n    {\"match\": " + Json(rule.match) + L", \"forms\": " + Json(rule.forms) + L"}";
    }
    return out + L"\n  ]";
}

template<class Group>
std::wstring Fields(const Group& group, const wchar_t* indent) {
    std::wstring out;
    auto field = [&](const wchar_t* key, const auto& items) {
        if (items.empty()) return;
        if (!out.empty()) out += L',';
        out += indent;
        out += Json(key) + L": " + Json(items);
    };
    field(L"stripPrefixes", group.stripPrefixes);
    field(L"stripGpuSuffixes", group.stripGpuSuffixes);
    field(L"cpu", group.cpu);
    field(L"gpu", group.gpu);
    return out;
}
} // namespace

void Overrides::ApplyTo(Formatter& defaults) const {
    Merge(defaults.stripPrefixes, values.stripPrefixes, remove.stripPrefixes);
    Merge(defaults.stripGpuSuffixes, values.stripGpuSuffixes, remove.stripGpuSuffixes);
    Merge(defaults.cpu, values.cpu, remove.cpu);
    Merge(defaults.gpu, values.gpu, remove.gpu);
}

void Overrides::Subtract(const Formatter& original) {
    Difference(values.stripPrefixes, original.stripPrefixes, remove.stripPrefixes);
    Difference(values.stripGpuSuffixes, original.stripGpuSuffixes, remove.stripGpuSuffixes);
    Difference(values.cpu, original.cpu, remove.cpu);
    Difference(values.gpu, original.gpu, remove.gpu);
}

std::wstring Overrides::ToJson() const {
    auto fields = Fields(values, L"\n  ");
    auto removed = Fields(remove, L"\n    ");
    if (!removed.empty()) {
        if (!fields.empty()) fields += L',';
        fields += L"\n  \"remove\": {" + removed + L"\n  }";
    }
    return fields.empty() ? L"{}\n" : L"{" + fields + L"\n}\n";
}

} // namespace hardware_name
