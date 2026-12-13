#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <roapi.h>
#ifdef __MINGW32__
// MinGW defines both BYTE and boolean as unsigned char. Skip the unused
// duplicate IReference<boolean> specialization in windows.foundation.h.
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#endif
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include "core/hardware_name/formatter.hpp"
#include "core/config.hpp"
#include "resource.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace hardware_name {
namespace {
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
constexpr DWORD kMaxBytes = 128 * 1024;

std::string ExternalJson() {
    auto path = GetConfigIniPath();
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"hardware_names.json";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    std::string data;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= kMaxBytes) {
        data.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(file, data.data(), size.LowPart, &read, nullptr) || read != size.LowPart) data.clear();
    }
    CloseHandle(file);
    return data;
}

std::string_view EmbeddedJson() {
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_HARDWARE_NAMES), MAKEINTRESOURCEW(10));
    if (!resource) return {};
    auto data = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    return data ? std::string_view(data, SizeofResource(nullptr, resource)) : std::string_view{};
}

bool ReadText(const HString& value, std::wstring& text) {
    UINT32 length = 0;
    const wchar_t* raw = value.GetRawBuffer(&length);
    if (!length || length > 256 || raw[0] == L' ' || raw[length - 1] == L' ') return false;
    text.assign(raw, length);
    return std::none_of(text.begin(), text.end(), [](wchar_t c) { return c < 0x20; });
}

template<class Read>
bool ReadArray(IJsonObject* obj, const wchar_t* key, Read read) {
    ComPtr<IJsonArray> array;
    ComPtr<ABI::Windows::Foundation::Collections::IVector<IJsonValue*>> values;
    UINT32 count = 0;
    if (FAILED(obj->GetNamedArray(HStringReference(key).Get(), &array)) ||
        FAILED(array.As(&values)) || FAILED(values->get_Size(&count)) || count > 512) return false;
    for (UINT32 i = 0; i < count; ++i) {
        if (!read(array.Get(), i)) return false;
    }
    return true;
}

bool ReadList(IJsonObject* obj, const wchar_t* key, std::vector<std::wstring>& out) {
    return ReadArray(obj, key, [&](IJsonArray* array, UINT32 i) {
        HString text;
        return SUCCEEDED(array->GetStringAt(i, text.GetAddressOf())) && ReadText(text, out.emplace_back());
    });
}

bool ReadRules(IJsonObject* obj, const wchar_t* key, std::vector<Rule>& out) {
    return ReadArray(obj, key, [&](IJsonArray* array, UINT32 i) {
        ComPtr<IJsonObject> entry;
        HString match;
        auto& rule = out.emplace_back();
        return SUCCEEDED(array->GetObjectAt(i, &entry)) &&
            SUCCEEDED(entry->GetNamedString(HStringReference(L"match").Get(), match.GetAddressOf())) &&
            ReadText(match, rule.match) && ReadList(entry.Get(), L"forms", rule.forms) && rule.Valid();
    }) && !out.empty();
}

std::optional<Formatter> Parse(IJsonValueStatics* json, std::string_view data) {
    if (data.starts_with("\xEF\xBB\xBF")) data.remove_prefix(3);
    if (data.empty() || data.size() > kMaxBytes || data.find('\0') != data.npos) return {};
    std::wstring text(data.size(), L'\0');
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), static_cast<int>(data.size()),
        text.data(), static_cast<int>(text.size()));
    if (length <= 0) return {};
    text.resize(length);
    ComPtr<IJsonValue> value;
    ComPtr<IJsonObject> root;
    boolean ok = false;
    if (FAILED(json->TryParse(HStringReference(text.c_str()).Get(), &value, &ok)) ||
        !ok || FAILED(value->GetObject(&root))) return {};

    double schema = 0, revision = 0;
    Formatter rules;
    if (FAILED(root->GetNamedNumber(HStringReference(L"schemaVersion").Get(), &schema)) || schema != 1 ||
        FAILED(root->GetNamedNumber(HStringReference(L"rulesVersion").Get(), &revision)) ||
        !(revision >= 1 && revision <= UINT_MAX && std::floor(revision) == revision) ||
        !ReadList(root.Get(), L"stripPrefixes", rules.stripPrefixes) ||
        !ReadRules(root.Get(), L"cpu", rules.cpu) || !ReadRules(root.Get(), L"gpu", rules.gpu)) return {};
    rules.rulesVersion = static_cast<unsigned>(revision);
    return rules;
}
} // namespace

Formatter Formatter::Load() {
    Microsoft::WRL::Wrappers::RoInitializeWrapper init(RO_INIT_SINGLETHREADED);
    if (FAILED(init)) return {};
    ComPtr<IJsonValueStatics> json;
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Json_JsonValue).Get(),
            IID_PPV_ARGS(&json)))) return {};
    if (auto external = Parse(json.Get(), ExternalJson())) return std::move(*external);
    return Parse(json.Get(), EmbeddedJson()).value_or(Formatter{});
}
} // namespace hardware_name
