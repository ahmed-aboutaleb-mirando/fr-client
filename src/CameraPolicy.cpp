/**
 * @file CameraPolicy.cpp
 * @brief Implementation of the hot-reloaded camera allow-list policy.
 */

#include "CameraPolicy.hpp"
#include "Logger.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

// C++14: std::chrono::seconds binds this to a reference, so it needs a definition
constexpr int CAMERA_POLICY::RELOAD_INTERVAL_SECONDS;

#ifdef _WIN32
#include <windows.h>
#else
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
const char kPolicyFileName[] = "camera_policy.json";
const char kUsbVidPrefix[] = "usb#vid_";
const char kPidSeparator[] = "&pid_";

std::string Trim(const std::string &text)
{
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return std::string();
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string ToLowerAscii(const std::string &text)
{
    std::string lower = text;
    for (char &c : lower)
    {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    return lower;
}

bool HexNibble(char c, uint8_t &value)
{
    if (c >= '0' && c <= '9')
    {
        value = static_cast<uint8_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f')
    {
        value = static_cast<uint8_t>(10 + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'F')
    {
        value = static_cast<uint8_t>(10 + (c - 'A'));
        return true;
    }
    return false;
}

bool ParseHex4(const std::string &text, size_t pos, uint16_t &out)
{
    if (pos + 4 > text.size())
        return false;
    uint16_t value = 0;
    for (size_t i = 0; i < 4; ++i)
    {
        uint8_t nibble = 0;
        if (!HexNibble(text[pos + i], nibble))
            return false;
        value = static_cast<uint16_t>((value << 4) | nibble);
    }
    out = value;
    return true;
}

/// Parses "USB\\VID_2E03&PID_2205&MI_00" (any case) into the two IDs.
bool ParseHardwareId(const std::string &text, uint16_t &vendor_id, uint16_t &product_id)
{
    const std::string lower = ToLowerAscii(text);
    const size_t vid_pos = lower.find("vid_");
    const size_t pid_pos = lower.find("pid_");
    if (vid_pos == std::string::npos || pid_pos == std::string::npos)
        return false;
    return ParseHex4(lower, vid_pos + 4, vendor_id) &&
           ParseHex4(lower, pid_pos + 4, product_id);
}

bool ParseIdValue(const nlohmann::json &value, uint16_t &out)
{
    unsigned long parsed = 0;
    if (value.is_number_integer())
    {
        const long long number = value.get<long long>();
        if (number < 0 || number > 0xFFFF)
            return false;
        parsed = static_cast<unsigned long>(number);
    }
    else if (value.is_string())
    {
        std::string text = Trim(value.get<std::string>());
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
            text = text.substr(2);
        if (text.empty() || text.size() > 4)
            return false;
        for (char c : text)
        {
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                return false;
        }
        try
        {
            parsed = std::stoul(text, nullptr, 16);
        }
        catch (...)
        {
            return false;
        }
        if (parsed > 0xFFFF)
            return false;
    }
    else
    {
        return false;
    }
    out = static_cast<uint16_t>(parsed);
    return true;
}

bool ParseCameraEntry(const nlohmann::json &entry, ALLOWED_CAMERA &camera)
{
    if (!entry.is_object())
        return false;

    uint16_t vendor_id = 0;
    uint16_t product_id = 0;
    bool have_ids = false;

    if (entry.contains("hardware_id"))
    {
        if (!entry["hardware_id"].is_string())
            return false;
        have_ids = ParseHardwareId(entry["hardware_id"].get<std::string>(), vendor_id, product_id);
    }
    else
    {
        bool have_vendor = false;
        bool have_product = false;
        if (entry.contains("vendor_id"))
            have_vendor = ParseIdValue(entry["vendor_id"], vendor_id);
        if (!have_vendor && entry.contains("vid"))
            have_vendor = ParseIdValue(entry["vid"], vendor_id);
        if (entry.contains("product_id"))
            have_product = ParseIdValue(entry["product_id"], product_id);
        if (!have_product && entry.contains("pid"))
            have_product = ParseIdValue(entry["pid"], product_id);
        have_ids = have_vendor && have_product;
    }

    if (!have_ids)
        return false;

    camera.vendor_id = vendor_id;
    camera.product_id = product_id;
    if (entry.contains("name") && entry["name"].is_string())
        camera.name = entry["name"].get<std::string>();
    return true;
}

bool ParsePolicy(const std::string &text, CAMERA_POLICY_SNAPSHOT &snapshot, std::string &error)
{
    try
    {
        // ignore_comments: lets administrators annotate the policy file
        const nlohmann::json root = nlohmann::json::parse(text, nullptr, true, true);
        if (!root.is_object())
        {
            error = "root is not a JSON object";
            return false;
        }

        const bool has_allow = root.contains("allow_any_camera");
        const bool has_list = root.contains("allowed_cameras");
        if (!has_allow && !has_list)
        {
            error = "missing allow_any_camera / allowed_cameras";
            return false;
        }

        CAMERA_POLICY_SNAPSHOT parsed;
        parsed.allow_any = false;
        if (has_allow)
        {
            if (!root["allow_any_camera"].is_boolean())
            {
                error = "allow_any_camera must be true or false";
                return false;
            }
            parsed.allow_any = root["allow_any_camera"].get<bool>();
        }

        // With allow_any set, the list is irrelevant, so a stale/broken list does not
        // prevent the deliberate "allow everything" switch from working.
        if (parsed.allow_any)
        {
            snapshot = parsed;
            return true;
        }

        if (!has_list || !root["allowed_cameras"].is_array())
        {
            error = "allowed_cameras must be an array";
            return false;
        }
        for (const nlohmann::json &entry : root["allowed_cameras"])
        {
            ALLOWED_CAMERA camera;
            if (!ParseCameraEntry(entry, camera))
            {
                error = "invalid allowed_cameras entry";
                return false;
            }
            parsed.allowed.push_back(camera);
        }
        if (parsed.allowed.empty())
        {
            error = "allowed_cameras is empty";
            return false;
        }

        snapshot = parsed;
        return true;
    }
    catch (const std::exception &e)
    {
        error = e.what();
        return false;
    }
}

std::string JoinPath(const std::string &directory, const std::string &name)
{
    if (directory.empty())
        return name;
#ifdef _WIN32
    const char separator = '\\';
    const char alt_separator = '/';
#else
    const char separator = '/';
    const char alt_separator = '/';
#endif
    const char last = directory[directory.size() - 1];
    if (last == separator || last == alt_separator)
        return directory + name;
    return directory + separator + name;
}

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string &text)
{
    if (text.empty())
        return std::wstring();
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0)
        return std::wstring();
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        &wide[0], length);
    return wide;
}

std::string WideToUtf8(const std::wstring &text)
{
    if (text.empty())
        return std::string();
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return std::string();
    std::string utf8(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        &utf8[0], length, nullptr, nullptr);
    return utf8;
}

std::string GetEnvironmentUtf8(const wchar_t *name)
{
    const DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0)
        return std::string();
    std::wstring value(static_cast<size_t>(length), L'\0');
    const DWORD written = GetEnvironmentVariableW(name, &value[0], length);
    if (written == 0 || written >= length)
        return std::string();
    value.resize(static_cast<size_t>(written));
    return WideToUtf8(value);
}

std::string ExecutableDirectory()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, &buffer[0],
                                                static_cast<DWORD>(buffer.size()));
        if (length == 0)
            return std::string();
        if (length < buffer.size())
        {
            buffer.resize(static_cast<size_t>(length));
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    const size_t slash = buffer.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        buffer.resize(slash);
    return WideToUtf8(buffer);
}

bool FileExists(const std::string &path)
{
    const DWORD attributes = GetFileAttributesW(Utf8ToWide(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
#else
std::string ExecutableDirectory()
{
    char buffer[PATH_MAX] = {0};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length <= 0)
        return std::string();
    std::string path(buffer, static_cast<size_t>(length));
    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos)
        path.resize(slash);
    return path;
}

bool FileExists(const std::string &path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}
#endif

bool ReadTextFile(const std::string &path, std::string &text)
{
#ifdef _WIN32
    std::ifstream file(Utf8ToWide(path).c_str(), std::ios::binary);
#else
    std::ifstream file(path.c_str(), std::ios::binary);
#endif
    if (!file.is_open())
        return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (file.bad())
        return false;
    text = buffer.str();
    // Editors on Windows may prepend a UTF-8 BOM; JSON parsers reject it.
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
    {
        text.erase(0, 3);
    }
    return true;
}

/// Paths to try, in priority order. An explicit environment override is exclusive.
std::vector<std::string> PolicyCandidates()
{
    std::vector<std::string> candidates;
#ifdef _WIN32
    const std::string override_path = GetEnvironmentUtf8(L"MIRANDO_CAMERA_POLICY");
    if (!override_path.empty())
    {
        candidates.push_back(override_path);
        return candidates;
    }
    const std::string program_data = GetEnvironmentUtf8(L"PROGRAMDATA");
    if (!program_data.empty())
        candidates.push_back(JoinPath(JoinPath(program_data, "Mirando"), kPolicyFileName));
#else
    const char *override_path = std::getenv("MIRANDO_CAMERA_POLICY");
    if (override_path != nullptr && override_path[0] != '\0')
    {
        candidates.push_back(override_path);
        return candidates;
    }
    candidates.push_back(JoinPath("/etc/mirando", kPolicyFileName));
#endif
    const std::string exe_dir = ExecutableDirectory();
    if (!exe_dir.empty())
        candidates.push_back(JoinPath(exe_dir, kPolicyFileName));
    return candidates;
}

std::string ResolvePolicyPath()
{
    const std::vector<std::string> candidates = PolicyCandidates();
    for (const std::string &path : candidates)
    {
        if (FileExists(path))
            return path;
    }
    return candidates.empty() ? std::string() : candidates.front();
}
} // namespace

CAMERA_POLICY &CAMERA_POLICY::Instance()
{
    static CAMERA_POLICY policy;
    return policy;
}

CAMERA_POLICY_SNAPSHOT CAMERA_POLICY::Snapshot()
{
    std::lock_guard<std::mutex> lock(att_mutex);
    const auto now = std::chrono::steady_clock::now();
    if (!att_refreshed_once ||
        now - att_last_refresh >= std::chrono::seconds(RELOAD_INTERVAL_SECONDS))
    {
        RefreshLocked();
        att_last_refresh = now;
        att_refreshed_once = true;
    }
    return att_snapshot;
}

void CAMERA_POLICY::ReloadNow()
{
    std::lock_guard<std::mutex> lock(att_mutex);
    RefreshLocked();
    att_last_refresh = std::chrono::steady_clock::now();
    att_refreshed_once = true;
}

void CAMERA_POLICY::RefreshLocked()
{
    const std::string path = ResolvePolicyPath();
    CAMERA_POLICY_SNAPSHOT next;
    next.allow_any = true;
    next.loaded_from_file = false;
    next.source_path = path;

    std::string log;
    std::string text;
    std::string error;
    if (path.empty() || !FileExists(path))
    {
        log = "Camera policy: no file found at " +
              (path.empty() ? std::string("(no candidate path)") : path) +
              "; allowing any camera";
    }
    else if (!ReadTextFile(path, text))
    {
        log = "Camera policy: cannot read " + path + "; allowing any camera";
    }
    else if (!ParsePolicy(text, next, error))
    {
        next.allow_any = true;
        next.loaded_from_file = false;
        next.allowed.clear();
        log = "Camera policy: invalid " + path + " (" + error + "); allowing any camera";
    }
    else
    {
        next.loaded_from_file = true;
        next.source_path = path;
        log = "Camera policy: loaded " + path + " (allow_any=" +
              (next.allow_any ? "true" : "false") + ", cameras=" +
              std::to_string(next.allowed.size()) + ")";
    }

    att_snapshot = next;
    if (log != att_last_log)
    {
        DEBUG_LOG(log);
        att_last_log = log;
    }
}

bool CAMERA_POLICY::IsDevicePathAllowed(const std::string &device_path,
                                        const CAMERA_POLICY_SNAPSHOT &policy)
{
    if (policy.allow_any)
        return true;
    if (device_path.empty())
        return false;

    const std::string lower = ToLowerAscii(device_path);
    size_t pos = 0;
    if (lower.compare(0, 4, "\\\\?\\") == 0)
        pos = 4;

    const size_t vid_prefix_length = sizeof(kUsbVidPrefix) - 1;
    if (lower.compare(pos, vid_prefix_length, kUsbVidPrefix) != 0)
        return false;
    pos += vid_prefix_length;

    uint16_t vendor_id = 0;
    uint16_t product_id = 0;
    if (!ParseHex4(lower, pos, vendor_id))
        return false;
    pos += 4;

    const size_t pid_separator_length = sizeof(kPidSeparator) - 1;
    if (lower.compare(pos, pid_separator_length, kPidSeparator) != 0)
        return false;
    pos += pid_separator_length;

    if (!ParseHex4(lower, pos, product_id))
        return false;
    pos += 4;

    // The ID pair must end there, not continue into a longer value
    if (pos < lower.size() && lower[pos] != '&' && lower[pos] != '#' && lower[pos] != '\\')
        return false;

    for (const ALLOWED_CAMERA &camera : policy.allowed)
    {
        if (camera.vendor_id == vendor_id && camera.product_id == product_id)
            return true;
    }
    return false;
}
