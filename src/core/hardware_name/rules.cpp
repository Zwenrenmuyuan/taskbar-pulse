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
#include "core/hardware_name/overrides.hpp"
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

std::string ExternalJson(const std::wstring& path) {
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

std::string_view EmbeddedJson(int id) {
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (!resource) return {};
    auto data = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    return data ? std::string_view(data, SizeofResource(nullptr, resource)) : std::string_view{};
}

// A failed migration must never prevent loading the edits in memory.
void SaveMigration(const std::wstring& path, const std::string& original, const std::wstring& text) {
    auto backup = path + L".v1.bak";
    if (GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0 || size > static_cast<int>(kMaxBytes)) return;
    std::string bytes(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
            bytes.data(), size, nullptr, nullptr)) return;

    const auto temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    const bool ok = WriteFile(file, bytes.data(), size, &written, nullptr) &&
        written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!ok || ExternalJson(path) != original ||
        !ReplaceFileW(path.c_str(), temp.c_str(), backup.c_str(), 0, nullptr, nullptr))
        DeleteFileW(temp.c_str());
}

bool Missing(IJsonObject* obj, const wchar_t* key) {
    ComPtr<ABI::Windows::Foundation::Collections::IMap<HSTRING, IJsonValue*>> fields;
    boolean found = false;
    return SUCCEEDED(obj->QueryInterface(IID_PPV_ARGS(&fields))) &&
        SUCCEEDED(fields->HasKey(HStringReference(key).Get(), &found)) && !found;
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
    if (Missing(obj, key)) return true;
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
    });
}

std::optional<Overrides> Parse(IJsonValueStatics* json, std::string_view data) {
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

    Overrides edits;
    auto& rules = edits.values;
    if (!ReadList(root.Get(), L"stripPrefixes", rules.stripPrefixes) ||
        !ReadList(root.Get(), L"stripGpuSuffixes", rules.stripGpuSuffixes) ||
        !ReadRules(root.Get(), L"cpu", rules.cpu) || !ReadRules(root.Get(), L"gpu", rules.gpu)) return {};

    if (!Missing(root.Get(), L"remove")) {
        ComPtr<IJsonObject> remove;
        if (FAILED(root->GetNamedObject(HStringReference(L"remove").Get(), &remove)) ||
            !ReadList(remove.Get(), L"stripPrefixes", edits.remove.stripPrefixes) ||
            !ReadList(remove.Get(), L"stripGpuSuffixes", edits.remove.stripGpuSuffixes) ||
            !ReadList(remove.Get(), L"cpu", edits.remove.cpu) ||
            !ReadList(remove.Get(), L"gpu", edits.remove.gpu)) return {};
    }

    double schema = 0, revision = 0;
    if (!Missing(root.Get(), L"schemaVersion") &&
        (FAILED(root->GetNamedNumber(HStringReference(L"schemaVersion").Get(), &schema)) || schema != 1)) return {};
    if (!Missing(root.Get(), L"rulesVersion")) {
        if (FAILED(root->GetNamedNumber(HStringReference(L"rulesVersion").Get(), &revision)) ||
            !(revision >= 1 && revision <= UINT_MAX && std::floor(revision) == revision)) return {};
        // Only a complete versioned template can express deletions by omission.
        if (schema == 1 && !Missing(root.Get(), L"stripPrefixes") && !rules.cpu.empty() &&
            !rules.gpu.empty() && Missing(root.Get(), L"remove"))
            rules.rulesVersion = static_cast<unsigned>(revision);
    }
    return edits;
}
} // namespace

Formatter Formatter::Load() {
    Microsoft::WRL::Wrappers::RoInitializeWrapper init(RO_INIT_SINGLETHREADED);
    if (FAILED(init)) return {};
    ComPtr<IJsonValueStatics> json;
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Json_JsonValue).Get(),
            IID_PPV_ARGS(&json)))) return {};
    auto builtin = Parse(json.Get(), EmbeddedJson(IDR_HARDWARE_NAMES));
    if (!builtin || !builtin->values.rulesVersion) return {};

    auto path = GetConfigIniPath();
    path.resize(path.find_last_of(L"\\/") + 1);
    path += L"hardware_names.json";
    const auto data = ExternalJson(path);
    if (auto edits = Parse(json.Get(), data)) {
        if (edits->values.rulesVersion == 1) {
            auto original = Parse(json.Get(), EmbeddedJson(IDR_HARDWARE_NAMES_V1));
            if (original && original->values.rulesVersion == 1) {
                edits->Subtract(original->values);
                SaveMigration(path, data, edits->ToJson());
            }
        }
        edits->ApplyTo(builtin->values);
    }
    return std::move(builtin->values);
}
} // namespace hardware_name
