#include "core/hardware_name/formatter.hpp"
#include <algorithm>
#include <cwchar>
#include <cwctype>

namespace hardware_name {
namespace {
using View = std::wstring_view;
constexpr View kTier = L"{tier}";
constexpr View kModel = L"{model}";

bool StartsWith(View text, View prefix) {
    return prefix.empty() || (text.size() >= prefix.size() &&
        _wcsnicmp(text.data(), prefix.data(), prefix.size()) == 0);
}

std::wstring Clean(Device device, View raw) {
    std::wstring text;
    for (View tail = raw; !tail.empty();) {
        if (StartsWith(tail, L"(TM)")) { tail.remove_prefix(4); continue; }
        if (StartsWith(tail, L"(R)")) { tail.remove_prefix(3); continue; }
        const auto ch = tail.front();
        tail.remove_prefix(1);
        if (ch == L'™' || ch == L'®') continue;
        if (std::iswspace(ch)) {
            if (!text.empty() && text.back() != L' ') text += L' ';
        } else {
            text += ch;
        }
    }
    if (text.ends_with(L' ')) text.pop_back();
    if (device == Device::Gpu) return text;

    // Drop clock, integrated graphics and core count descriptions from CPU brands.
    for (const auto suffix : {L" @ ", L" with ", L" CPU", L" Processor"}) {
        auto pos = text.find(suffix);
        if (pos != View::npos && pos > 0) text.resize(pos);
    }
    auto space = text.rfind(L' ');
    if (space != View::npos) {
        const View last = View(text).substr(space + 1);
        auto end = last.find_first_not_of(L"0123456789");
        if (end > 0 && end != View::npos && (last.substr(end) == L"-Core" || last.substr(end) == L"-core"))
            text.resize(space);
    }
    // "13th Gen Intel Core ..." and newer brands without a generation prefix.
    auto gen = text.find(L" Gen ");
    if (gen != View::npos && gen == text.find(L' ') && std::iswdigit(text.front())) text.erase(0, gen + 5);
    return text;
}

// A tier captures digits only. The model consumes the entire remaining name,
// including any multi-word suffix such as "Ti SUPER".
bool Match(View pattern, View text, View& tier, View& model) {
    const bool hasModel = pattern.ends_with(kModel);
    if (hasModel) pattern.remove_suffix(kModel.size());
    auto pos = pattern.find(kTier);
    if (pos != View::npos) {
        if (!StartsWith(text, pattern.substr(0, pos))) return false;
        text.remove_prefix(pos);
        tier = text.substr(0, text.find_first_not_of(L"0123456789"));
        if (tier.empty()) return false;
        text.remove_prefix(tier.size());
        pattern.remove_prefix(pos + kTier.size());
    }
    if (!StartsWith(text, pattern)) return false;
    model = text.substr(pattern.size());
    return hasModel ? !model.empty() : model.empty();
}

void Replace(std::wstring& text, View token, View value) {
    auto pos = text.find(token);
    if (pos != View::npos) text.replace(pos, token.size(), value);
}
} // namespace

bool Rule::Valid() const {
    auto validTokens = [](std::wstring text) {
        Replace(text, kTier, L"");
        Replace(text, kModel, L"");
        return text.find_first_of(L"{}") == View::npos;
    };
    if (match.empty() || forms.empty() || !validTokens(match)) return false;
    if (match.find(kModel) != View::npos && !match.ends_with(kModel)) return false;
    const bool hasTier = match.find(kTier) != View::npos;
    for (const auto& form : forms) {
        if (form.empty() || !validTokens(form)) return false;
        if (!hasTier && form.find(kTier) != View::npos) return false;
        if ((form.find(kModel) != View::npos) != match.ends_with(kModel)) return false;
    }
    return true;
}

std::vector<std::wstring> Formatter::Candidates(Device device, View raw) const {
    const auto cleaned = Clean(device, raw);
    View text = cleaned;
    size_t strip = 0;
    for (const auto& prefix : stripPrefixes) {
        if (prefix.size() > strip && text.size() > prefix.size() &&
            text[prefix.size()] == L' ' && StartsWith(text, prefix)) strip = prefix.size();
    }
    if (strip) text.remove_prefix(strip + 1);

    const auto withSuffix = text;
    if (device == Device::Gpu) {
        size_t suffixLength = 0;
        for (const auto& suffix : stripGpuSuffixes) {
            if (suffix.size() <= suffixLength || text.size() <= suffix.size()) continue;
            const auto start = text.size() - suffix.size();
            if (text[start - 1] == L' ' && StartsWith(text.substr(start), suffix))
                suffixLength = suffix.size();
        }
        if (suffixLength) text.remove_suffix(suffixLength + 1);
    }

    for (const auto& rule : device == Device::Cpu ? cpu : gpu) {
        View tier, model;
        // A local pattern may explicitly name a suffix added to the defaults later.
        if (!Match(rule.match, text, tier, model) &&
            (text.size() == withSuffix.size() || !Match(rule.match, withSuffix, tier, model))) continue;
        auto options = rule.forms;
        for (auto& option : options) {
            Replace(option, kTier, tier);
            Replace(option, kModel, model);
        }
        return options;
    }
    return {std::wstring(text)};
}

std::wstring Formatter::Fit(Device device, View raw,
                            const std::function<bool(const std::wstring&)>& fits) const {
    const auto names = Candidates(device, raw);
    for (const auto& name : names) {
        if (fits(name)) return name;
    }

    const auto& last = names.back();
    std::wstring tail = L"…";
    for (size_t i = last.size(); i > 0;) {
        const auto ch = last[--i];
        if (ch >= 0xdc00 && ch <= 0xdfff) continue; // Never split a UTF-16 pair.
        auto shorter = L"…" + last.substr(i);
        if (!fits(shorter)) break;
        tail = std::move(shorter);
    }

    // Prefer the whole model token if a long description would clip its digits.
    const auto digit = last.find_last_of(L"0123456789");
    if (digit != View::npos) {
        const auto space = last.rfind(L' ', digit);
        const auto start = space == View::npos ? 0 : space + 1;
        const auto model = last.substr(start, last.find(L' ', digit) - start);
        if (tail.find(model) == View::npos && fits(model)) return model;
    }
    return tail;
}

} // namespace hardware_name
