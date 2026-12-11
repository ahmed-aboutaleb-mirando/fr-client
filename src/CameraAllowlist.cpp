/**
 * @file CameraAllowlist.cpp
 * @brief Implementation of the strict camera allowlist (see CameraAllowlist.hpp)
 * @author Mirando Team
 * @version 1.0
 * @date 2026
 */

#ifdef _WIN32
#include <windows.h>
#include <dshow.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#endif

#include "CameraAllowlist.hpp"
#include "Config.hpp"

#include <cwctype>
#include <set>

namespace camera_allowlist
{
namespace
{
std::wstring Lower(const std::wstring &text)
{
    std::wstring lower(text);
    for (wchar_t &c : lower)
        c = static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(c)));
    return lower;
}

/// Splits on sep and keeps empty parts, so "a##b" does not pass as "a#b"
std::vector<std::wstring> Split(const std::wstring &text, wchar_t sep)
{
    std::vector<std::wstring> parts;
    std::wstring::size_type start = 0;
    for (;;)
    {
        const std::wstring::size_type end = text.find(sep, start);
        if (end == std::wstring::npos)
        {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

/**
 * @brief Splits a device interface path such as
 * "\\?\usb#vid_2e03&pid_2205&mi_00#6&2b0b5b1&0&0000#{e5323777-...}\global"
 * into its lowercase "#" parts: bus, hardware, instance, interface class.
 * @return false when the bus, hardware or instance part is missing or empty
 */
bool SplitInterfacePath(const std::wstring &path, std::vector<std::wstring> &parts)
{
    std::wstring lower = Lower(path);
    if (lower.compare(0, 4, L"\\\\?\\") == 0 || lower.compare(0, 4, L"\\??\\") == 0)
        lower.erase(0, 4);
    parts = Split(lower, L'#');
    return parts.size() >= 3 && !parts[0].empty() && !parts[1].empty() && !parts[2].empty();
}
} // namespace

Rule ConfiguredRule()
{
    return Rule{Lower(CAMERA_ALLOWED_VID), Lower(CAMERA_ALLOWED_PID), Lower(CAMERA_ALLOWED_MI)};
}

Verdict Classify(const Entry &entry, const Rule &rule)
{
    if (!entry.readable)
        return Verdict::Unreadable;
    // A DirectShow filter with no device path is software, e.g. a virtual camera
    if (entry.path.empty())
        return Verdict::Foreign;

    std::vector<std::wstring> parts;
    if (!SplitInterfacePath(entry.path, parts))
        return Verdict::Foreign;
    // Software (swd), root-enumerated and remote desktop devices are not on the USB bus
    if (parts[0] != L"usb")
        return Verdict::Foreign;

    // The hardware part of a USB video interface is exactly "vid_XXXX&pid_XXXX&mi_XX".
    // Compare whole tokens: "pid_22051" or a VID/PID in the instance part must not pass.
    const std::vector<std::wstring> tokens = Split(parts[1], L'&');
    if (tokens.size() != 3 ||
        tokens[0] != L"vid_" + Lower(rule.vid) ||
        tokens[1] != L"pid_" + Lower(rule.pid) ||
        tokens[2] != L"mi_" + Lower(rule.mi))
        return Verdict::Foreign;

    return Verdict::Allowed;
}

std::wstring DeviceKey(const std::wstring &path)
{
    std::vector<std::wstring> parts;
    if (!SplitInterfacePath(path, parts))
        return Lower(path);
    return parts[0] + L"#" + parts[1] + L"#" + parts[2];
}

Evaluation Evaluate(const std::vector<Entry> &entries, const Rule &rule)
{
    Evaluation evaluation;
    std::set<std::wstring> allowed_keys;
    for (const Entry &entry : entries)
    {
        switch (Classify(entry, rule))
        {
        case Verdict::Allowed:
            allowed_keys.insert(DeviceKey(entry.path));
            break;
        case Verdict::Foreign:
            evaluation.foreign.push_back(entry);
            break;
        case Verdict::Unreadable:
            evaluation.unreadable++;
            break;
        }
    }
    evaluation.allowed_devices = allowed_keys.size();
    return evaluation;
}

std::string ToUtf8(const std::wstring &text)
{
    if (text.empty())
        return std::string();
#ifdef _WIN32
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        return std::string();
    std::string utf8(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &utf8[0], size, nullptr, nullptr);
    return utf8;
#else
    // Logs only: keep ASCII, mark the rest
    std::string ascii;
    for (wchar_t c : text)
        ascii.push_back(c < 0x80 ? static_cast<char>(c) : '?');
    return ascii;
#endif
}

std::string Describe(const Entry &entry)
{
    std::string line = entry.source == Source::MediaFoundation ? "MF" : "DShow";
    line += " \"" + ToUtf8(entry.name) + "\" ";
    if (!entry.readable)
        line += "(identity could not be read)";
    else if (entry.path.empty())
        line += "(no device path: software filter)";
    else
        line += ToUtf8(entry.path);
    return line;
}

#ifdef _WIN32
namespace
{
/// COM for this thread, once. Never uninitialized: the check threads run for the process's
/// life, and the state-machine thread shares COM with OpenCV's DirectShow backend.
void EnsureCom()
{
    static thread_local bool initialized = false;
    if (initialized)
        return;
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // RPC_E_CHANGED_MODE: the thread already has COM in another mode, usable as it is
    if (SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE)
        initialized = true;
}

bool ListMediaFoundation(std::vector<Entry> &out, std::size_t &count)
{
    count = 0;
    if (FAILED(MFStartup(MF_VERSION)))
        return false;

    IMFAttributes *attributes = nullptr;
    IMFActivate **devices = nullptr;
    UINT32 device_count = 0;
    bool ok = false;

    HRESULT hr = MFCreateAttributes(&attributes, 1);
    if (SUCCEEDED(hr))
        hr = attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    if (SUCCEEDED(hr))
        hr = MFEnumDeviceSources(attributes, &devices, &device_count);
    if (SUCCEEDED(hr))
    {
        ok = true;
        count = device_count;
        for (UINT32 i = 0; i < device_count; ++i)
        {
            Entry entry{Source::MediaFoundation, false, std::wstring(), std::wstring()};
            WCHAR *text = nullptr;
            UINT32 length = 0;
            if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &text, &length)) && text != nullptr)
            {
                entry.readable = true;
                entry.path.assign(text, length);
                CoTaskMemFree(text);
            }
            text = nullptr;
            if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &text, &length)) && text != nullptr)
            {
                entry.name.assign(text, length);
                CoTaskMemFree(text);
            }
            devices[i]->Release();
            out.push_back(entry);
        }
        CoTaskMemFree(devices);
    }
    if (attributes != nullptr)
        attributes->Release();
    MFShutdown(); // MFStartup and MFShutdown are counted: this does not stop the client's own MF
    return ok;
}

std::wstring ReadBagString(IPropertyBag *bag, const wchar_t *property)
{
    std::wstring value;
    VARIANT variant;
    VariantInit(&variant);
    if (SUCCEEDED(bag->Read(property, &variant, nullptr)) && variant.vt == VT_BSTR && variant.bstrVal != nullptr)
        value.assign(variant.bstrVal, SysStringLen(variant.bstrVal));
    VariantClear(&variant);
    return value;
}

/// Every moniker of the video input category, in the order OpenCV's CAP_DSHOW backend counts
/// them, so an index into `out` is the index to open
bool ListDirectShow(std::vector<Entry> &out)
{
    EnsureCom();
    ICreateDevEnum *device_enum = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum,
                                  reinterpret_cast<void **>(&device_enum));
    if (FAILED(hr) || device_enum == nullptr)
        return false;

    IEnumMoniker *monikers = nullptr;
    hr = device_enum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &monikers, 0);
    device_enum->Release();
    if (hr == S_FALSE)
        return true; // the category is empty: no video input device at all
    if (FAILED(hr) || monikers == nullptr)
        return false;

    for (;;)
    {
        IMoniker *moniker = nullptr;
        hr = monikers->Next(1, &moniker, nullptr);
        if (hr != S_OK || moniker == nullptr)
            break;
        Entry entry{Source::DirectShow, false, std::wstring(), std::wstring()};
        IPropertyBag *bag = nullptr;
        if (SUCCEEDED(moniker->BindToStorage(nullptr, nullptr, IID_IPropertyBag, reinterpret_cast<void **>(&bag))) && bag != nullptr)
        {
            entry.readable = true;
            // Hardware has a DevicePath; a software filter (virtual camera) has none
            entry.path = ReadBagString(bag, L"DevicePath");
            entry.name = ReadBagString(bag, L"FriendlyName");
            bag->Release();
        }
        moniker->Release();
        out.push_back(entry);
    }
    monikers->Release();
    // S_FALSE: the end of the list. Anything else (e.g. the list changed underneath) failed.
    return hr == S_FALSE;
}
} // namespace

ScanResult Scan()
{
    EnsureCom();
    ScanResult result;
    result.mf_ok = ListMediaFoundation(result.entries, result.mf_count);
    result.dshow_ok = ListDirectShow(result.entries);
    return result;
}

int FindAllowedDirectShowIndex(const Rule &rule, std::wstring &key_out)
{
    key_out.clear();
    std::vector<Entry> entries;
    if (!ListDirectShow(entries))
        return -1;
    int index = -1;
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (Classify(entries[i], rule) != Verdict::Allowed)
            continue;
        const std::wstring key = DeviceKey(entries[i].path);
        if (index == -1)
        {
            index = static_cast<int>(i);
            key_out = key;
        }
        else if (key != key_out)
        {
            // Two allowed cameras: no way to tell which one to use
            key_out.clear();
            return -1;
        }
    }
    return index;
}
#endif
} // namespace camera_allowlist
