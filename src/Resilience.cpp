/**
 * @file Resilience.cpp
 * @brief Implementation of Resilience.hpp
 */

#ifdef _WIN32
#include "Resilience.hpp"

#include <sddl.h>
#include <tlhelp32.h>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace resil
{
std::wstring UserSid()
{
    static std::wstring cached;
    if (!cached.empty())
        return cached;

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return L"unknown";
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buf(size);
    LPWSTR sid = nullptr;
    if (size && GetTokenInformation(token, TokenUser, buf.data(), size, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buf.data())->User.Sid, &sid))
    {
        cached = sid;
        LocalFree(sid);
    }
    CloseHandle(token);
    return cached.empty() ? L"unknown" : cached;
}

std::wstring StopEventName()
{
    return L"Global\\Mirando.FRClient.Stop." + UserSid();
}

std::wstring BackstopTaskName()
{
    return L"Mirando FaceRecognitionObjectDetection Guard " + UserSid();
}

HANDLE OpenStopEvent()
{
    return CreateEventW(nullptr, TRUE, FALSE, StopEventName().c_str());
}

bool IsInstallerRunning()
{
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, L"Global\\_MSIExecute");
    if (h)
    {
        CloseHandle(h);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED; // exists, but we may not open it
}

std::wstring ExeDir()
{
    wchar_t path[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    std::wstring s(path, n);
    size_t slash = s.find_last_of(L"\\/");
    return (slash == std::wstring::npos) ? L"" : s.substr(0, slash + 1);
}

bool FileExists(const std::wstring &path)
{
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

HANDLE FindProcessInSession(const std::wstring &fullPath)
{
    size_t slash = fullPath.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? fullPath : fullPath.substr(slash + 1);

    DWORD mySession = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &mySession);

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return nullptr;

    HANDLE found = nullptr;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok && !found; ok = Process32NextW(snap, &pe))
    {
        if (_wcsicmp(pe.szExeFile, name.c_str()) != 0 || pe.th32ProcessID == GetCurrentProcessId())
            continue;
        DWORD session = 0;
        if (!ProcessIdToSessionId(pe.th32ProcessID, &session) || session != mySession)
            continue;
        HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        if (!h)
            continue;
        wchar_t image[MAX_PATH * 2];
        DWORD len = ARRAYSIZE(image);
        if (QueryFullProcessImageNameW(h, 0, image, &len) && _wcsicmp(image, fullPath.c_str()) == 0)
            found = h;
        else
            CloseHandle(h);
    }
    CloseHandle(snap);
    return found;
}

HANDLE Launch(const std::wstring &path, const std::wstring &args)
{
    std::wstring cmd = L"\"" + path + L"\"";
    if (!args.empty())
        cmd += L" " + args;
    size_t slash = path.find_last_of(L"\\/");
    std::wstring dir = (slash == std::wstring::npos) ? L"" : path.substr(0, slash);

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(path.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi))
    {
        Trace(L"Launch failed (" + std::to_wstring(GetLastError()) + L"): " + path);
        return nullptr;
    }
    CloseHandle(pi.hThread);
    Trace(L"Launched " + path);
    return pi.hProcess;
}

void Trace(const std::wstring &msg)
{
    OutputDebugStringW((L"[FRClient] " + msg + L"\n").c_str());
}
} // namespace resil

#endif // _WIN32
