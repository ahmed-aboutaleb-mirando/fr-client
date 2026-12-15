/**
 * @file Guard.cpp
 * @brief ClientL3Guard.exe: keeps Client_L3.exe running in the user's session.
 *
 * Modes (command line):
 *   (none) | --start        Supervise: find or launch Client_L3.exe --guarded, restart it
 *                           ~3 s after it exits. --start = launched by the installer: wait
 *                           for the installation to finish instead of exiting.
 *   --stop [--remove-task]  Run by the installer before it replaces or removes files:
 *                           stop this user's guard and client. --remove-task (uninstall)
 *                           also deletes the backstop task.
 *                           After --start it also removes any older version that was
 *                           installed for all users (per-machine), with a UAC prompt.
 *   --check-uninstall-password
 *                           Run by the installer on uninstall: asks for the password in a
 *                           dialog (always; it cannot be given on the command line).
 *                           Exit code 0 = correct.
 *
 * Everything runs as the user: no service, no HKLM, no elevation.
 */

#include "Resilience.hpp"
#include "resource.h"

#include <bcrypt.h>
#include <comdef.h>
#include <msi.h>
#include <shellapi.h>
#include <taskschd.h>
#include <tlhelp32.h>

#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "taskschd.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "msi.lib")

using namespace resil;

namespace
{
HANDLE g_endSession = nullptr; ///< manual-reset: set when the session ends

/// Same UpgradeCode and Run value as in msi-builder/src/Variables.wxi
constexpr const wchar_t *kUpgradeCode = L"{AD1FEF89-3FDB-4F3A-B616-A8197D2E1863}";
constexpr const wchar_t *kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t *kRunValueName = L"FaceRecognitionObjectDetection_x32";

/* ------------------------------------------------------------------------ */
/* Older versions installed for all users (per-machine)                      */
/* ------------------------------------------------------------------------ */
/* A per-user package cannot remove them (different install context, needs  */
/* admin), so after installing, the guard removes them with a UAC prompt.    */

std::wstring MachineProductInfo(const wchar_t *productCode, const wchar_t *prop)
{
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD n = ARRAYSIZE(buf);
    if (MsiGetProductInfoExW(productCode, nullptr, MSIINSTALLCONTEXT_MACHINE, prop, buf, &n) != ERROR_SUCCESS)
        return L"";
    return buf;
}

/// Closes this user's processes running from `folder` (the old version's client)
void TerminateUnder(std::wstring folder)
{
    if (folder.empty())
        return;
    if (folder.back() != L'\\')
        folder += L'\\';
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
    {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                               pe.th32ProcessID);
        if (!p)
            continue;
        wchar_t image[MAX_PATH * 2];
        DWORD len = ARRAYSIZE(image);
        if (QueryFullProcessImageNameW(p, 0, image, &len) && _wcsnicmp(image, folder.c_str(), folder.size()) == 0)
        {
            Trace(L"Closing old version process: " + std::wstring(image));
            TerminateProcess(p, 0);
            WaitForSingleObject(p, 5000);
        }
        CloseHandle(p);
    }
    CloseHandle(snap);
}

DWORD WINAPI RemoveMachineInstalls(LPVOID)
{
    // Collect first: uninstalling changes the enumeration
    std::vector<std::wstring> codes;
    wchar_t code[39];
    for (DWORD i = 0; MsiEnumRelatedProductsW(kUpgradeCode, 0, i, code) == ERROR_SUCCESS; ++i)
        if (!MachineProductInfo(code, INSTALLPROPERTY_VERSIONSTRING).empty())
            codes.push_back(code);
    if (codes.empty())
        return 0;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool removed = false;
    for (const std::wstring &c : codes)
    {
        Trace(L"Removing per-machine version " + c);
        TerminateUnder(MachineProductInfo(c.c_str(), INSTALLPROPERTY_INSTALLLOCATION));

        std::wstring params = L"/x " + c + L" /qb /norestart";
        SHELLEXECUTEINFOW sei = {};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = L"runas"; // admin rights: UAC prompt
        sei.lpFile = L"msiexec.exe";
        sei.lpParameters = params.c_str();
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei) || !sei.hProcess)
        {
            Trace(L"Uninstall not started (UAC declined?): " + std::to_wstring(GetLastError()));
            continue;
        }
        WaitForSingleObject(sei.hProcess, INFINITE);
        DWORD exitCode = 1;
        GetExitCodeProcess(sei.hProcess, &exitCode);
        CloseHandle(sei.hProcess);
        Trace(L"Uninstall of " + c + L" exit code " + std::to_wstring(exitCode));
        removed = removed || exitCode == 0 || exitCode == ERROR_SUCCESS_REBOOT_REQUIRED;
    }
    CoUninitialize();

    // The old version used the same Run value name: put ours back if it removed it
    if (removed)
    {
        std::wstring value = L"\"" + ExeDir() + kGuardExe + L"\"";
        RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValueName, REG_SZ, value.c_str(),
                        (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Backstop scheduled task (Task Scheduler 2.0 COM API)                      */
/* ------------------------------------------------------------------------ */

std::wstring XmlEscape(const std::wstring &s)
{
    std::wstring out;
    for (wchar_t c : s)
    {
        switch (c)
        {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        case L'"': out += L"&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

/// Connects to the Task Scheduler root folder. COM must be initialized.
ITaskFolder *OpenRootFolder()
{
    ITaskService *service = nullptr;
    if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskService,
                                reinterpret_cast<void **>(&service))))
        return nullptr;
    ITaskFolder *root = nullptr;
    if (SUCCEEDED(service->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t())))
        service->GetFolder(_bstr_t(L"\\"), &root);
    service->Release();
    return root;
}

/// Every minute the task starts the guard; a second guard exits at once, so it only
/// matters when the guard and the client were both killed.
void RegisterBackstopTask(const std::wstring &guardPath)
{
    std::wstring dir = ExeDir();
    if (!dir.empty())
        dir.pop_back();
    std::wstring xml =
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<RegistrationInfo><Description>Restarts FaceRecognitionObjectDetection if it was closed.</Description></RegistrationInfo>"
        L"<Triggers><TimeTrigger>"
        L"<Repetition><Interval>PT1M</Interval><StopAtDurationEnd>false</StopAtDurationEnd></Repetition>"
        L"<StartBoundary>2025-01-01T00:00:00</StartBoundary><Enabled>true</Enabled>"
        L"</TimeTrigger></Triggers>"
        L"<Principals><Principal id=\"Author\"><UserId>" + UserSid() + L"</UserId>"
        L"<LogonType>InteractiveToken</LogonType><RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
        L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
        L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<AllowHardTerminate>true</AllowHardTerminate><StartWhenAvailable>false</StartWhenAvailable>"
        L"<RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>"
        L"<IdleSettings><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>"
        L"<AllowStartOnDemand>true</AllowStartOnDemand><Enabled>true</Enabled><Hidden>false</Hidden>"
        L"<RunOnlyIfIdle>false</RunOnlyIfIdle><WakeToRun>false</WakeToRun>"
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>7</Priority></Settings>"
        L"<Actions Context=\"Author\"><Exec><Command>\"" + XmlEscape(guardPath) + L"\"</Command>"
        L"<WorkingDirectory>" + XmlEscape(dir) + L"</WorkingDirectory></Exec></Actions>"
        L"</Task>";

    ITaskFolder *root = OpenRootFolder();
    if (!root)
    {
        Trace(L"Backstop task: cannot open the Task Scheduler");
        return;
    }
    IRegisteredTask *task = nullptr;
    HRESULT hr = root->RegisterTask(_bstr_t(BackstopTaskName().c_str()), _bstr_t(xml.c_str()),
                                    TASK_CREATE_OR_UPDATE, _variant_t(), _variant_t(),
                                    TASK_LOGON_INTERACTIVE_TOKEN, _variant_t(L""), &task);
    if (task)
        task->Release();
    root->Release();
    Trace(L"Backstop task register: hr=0x" + std::to_wstring(static_cast<unsigned long>(hr)));
}

void DeleteTasks(bool includeBackstop)
{
    ITaskFolder *root = OpenRootFolder();
    if (!root)
        return;
    if (includeBackstop)
        root->DeleteTask(_bstr_t(BackstopTaskName().c_str()), 0);
    root->DeleteTask(_bstr_t(kLegacyTaskName), 0);
    root->Release();
}

/* ------------------------------------------------------------------------ */
/* Session end: a hidden top-level window gets WM_QUERYENDSESSION/ENDSESSION */
/* ------------------------------------------------------------------------ */

LRESULT CALLBACK EndSessionWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_QUERYENDSESSION:
        return TRUE; // never block sign out or shutdown
    case WM_ENDSESSION:
        if (wp)
        {
            SetEvent(g_endSession);
            if (lp & ENDSESSION_CLOSEAPP) // Restart Manager asked us to close
                ExitProcess(0);
        }
        return 0;
    case WM_CLOSE:
        return 0; // no closing from the UI
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

DWORD WINAPI EndSessionThread(LPVOID)
{
    WNDCLASSW wc = {};
    wc.lpfnWndProc = EndSessionWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Mirando.FRClient.GuardWnd";
    RegisterClassW(&wc);
    // Top-level (not message-only) so it receives the end-session broadcasts; never shown
    CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"FRClient Guard", WS_POPUP, 0, 0, 0, 0,
                    nullptr, nullptr, wc.hInstance, nullptr);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/* Supervise                                                                 */
/* ------------------------------------------------------------------------ */

/// Waits `ms`; false if the stop event or session end fired meanwhile
bool Pause(HANDLE stop, DWORD ms)
{
    HANDLE hs[2] = {g_endSession, stop};
    return WaitForMultipleObjects(stop ? 2 : 1, hs, FALSE, ms) == WAIT_TIMEOUT;
}

int Supervise(bool fromInstaller)
{
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kGuardMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS)
        return 0; // a guard already runs in this session (normal for the backstop task)

    if (IsInstallerRunning())
    {
        if (!fromInstaller)
            return 0; // the backstop task retries in a minute
        for (int i = 0; i < 300 && IsInstallerRunning(); ++i)
            Sleep(1000);
    }

    HANDLE stop = OpenStopEvent();
    if (stop)
    {
        if (fromInstaller)
            ResetEvent(stop); // a stop left over from the upgrade that installed us
        else if (WaitForSingleObject(stop, 0) == WAIT_OBJECT_0)
            return 0; // being stopped right now
    }

    g_endSession = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    CloseHandle(CreateThread(nullptr, 0, EndSessionThread, nullptr, 0, nullptr));

    const std::wstring dir = ExeDir();
    const std::wstring guardPath = dir + kGuardExe;
    const std::wstring clientPath = dir + kClientExe;

    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        RegisterBackstopTask(guardPath);
        CoUninitialize();
    }

    // Just installed: remove older versions installed for all users (UAC prompt).
    // On its own thread so the client starts at once.
    if (fromInstaller)
        CloseHandle(CreateThread(nullptr, 0, RemoveMachineInstalls, nullptr, 0, nullptr));

    unsigned fastExits = 0;
    while (true)
    {
        if (!FileExists(clientPath))
            break; // uninstalled
        if (IsInstallerRunning())
        {
            if (!Pause(stop, 2000))
                break;
            continue;
        }

        bool adopted = true;
        HANDLE client = FindProcessInSession(clientPath);
        if (!client)
        {
            adopted = false;
            client = Launch(clientPath, L"--guarded");
        }
        const ULONGLONG started = GetTickCount64();

        if (client)
        {
            HANDLE hs[3] = {client, g_endSession, stop};
            DWORD r = WaitForMultipleObjects(stop ? 3 : 2, hs, FALSE, INFINITE);
            CloseHandle(client);
            if (r != WAIT_OBJECT_0)
                break; // session ending or stop requested
            Trace(L"Client exited");
        }

        // Back off if the client keeps dying right after start (broken exe or config)
        const bool fast = client && !adopted && GetTickCount64() - started < 30000;
        fastExits = (fast || !client) ? fastExits + 1 : 0;
        DWORD delay = kRestartDelayMs;
        for (unsigned i = 1; i < fastExits && delay < 60000; ++i)
            delay *= 2;
        if (!Pause(stop, delay < 60000 ? delay : 60000))
            break;
    }

    if (mutex)
        CloseHandle(mutex);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* --stop                                                                    */
/* ------------------------------------------------------------------------ */

bool IsOwnedByMe(DWORD pid)
{
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p)
        return false;
    bool mine = false;
    HANDLE token = nullptr;
    if (OpenProcessToken(p, TOKEN_QUERY, &token))
    {
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        std::vector<BYTE> buf(size);
        HANDLE myToken = nullptr;
        if (size && GetTokenInformation(token, TokenUser, buf.data(), size, &size) &&
            OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &myToken))
        {
            DWORD mySize = 0;
            GetTokenInformation(myToken, TokenUser, nullptr, 0, &mySize);
            std::vector<BYTE> myBuf(mySize);
            if (mySize && GetTokenInformation(myToken, TokenUser, myBuf.data(), mySize, &mySize))
                mine = EqualSid(reinterpret_cast<TOKEN_USER *>(buf.data())->User.Sid,
                                reinterpret_cast<TOKEN_USER *>(myBuf.data())->User.Sid) != FALSE;
            CloseHandle(myToken);
        }
        CloseHandle(token);
    }
    CloseHandle(p);
    return mine;
}

/// PIDs of this user's processes named `name`, in any folder (also older versions)
std::vector<DWORD> FindMine(const wchar_t *name)
{
    std::vector<DWORD> pids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return pids;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, name) == 0 && pe.th32ProcessID != GetCurrentProcessId() &&
            IsOwnedByMe(pe.th32ProcessID))
            pids.push_back(pe.th32ProcessID);
    CloseHandle(snap);
    return pids;
}

void TerminateAll(const wchar_t *name)
{
    for (DWORD pid : FindMine(name))
    {
        HANDLE p = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (p)
        {
            TerminateProcess(p, 0);
            WaitForSingleObject(p, 5000);
            CloseHandle(p);
        }
    }
}

int Stop(bool removeTask)
{
    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {
        DeleteTasks(removeTask);
        CoUninitialize();
    }

    HANDLE stop = OpenStopEvent();
    if (stop)
        SetEvent(stop);

    // Graceful: both exit when they see the event
    for (int i = 0; i < 100; ++i)
    {
        if (FindMine(kGuardExe).empty() && FindMine(kClientExe).empty())
            break;
        Sleep(100);
    }
    // Anything left (older versions do not know the event): guard first, then client
    TerminateAll(kGuardExe);
    TerminateAll(kClientExe);

    if (stop)
        CloseHandle(stop);
    return 0;
}

/* ------------------------------------------------------------------------ */
/* --check-uninstall-password                                                */
/* ------------------------------------------------------------------------ */

/// PBKDF2-SHA256(password, salt "Mirando.FRClient.Uninstall.v1", 200000 iterations, 32 bytes).
/// To change the password, regenerate this with PowerShell:
///   $k = New-Object Security.Cryptography.Rfc2898DeriveBytes(
///          [Text.Encoding]::UTF8.GetBytes('<new password>'),
///          [Text.Encoding]::UTF8.GetBytes('Mirando.FRClient.Uninstall.v1'), 200000,
///          [Security.Cryptography.HashAlgorithmName]::SHA256)
///   ($k.GetBytes(32) | % { $_.ToString('x2') }) -join ''
constexpr const char *kUninstallHash = "826d96e2c12b40cbbd584e35f25f7d089ffeab95fdbec28b60cbb871b297deea";
constexpr const char *kUninstallSalt = "Mirando.FRClient.Uninstall.v1";
constexpr ULONGLONG kUninstallIterations = 200000;

std::string ToUtf8(const std::wstring &w)
{
    if (w.empty())
        return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], len, nullptr, nullptr);
    return s;
}

bool PasswordMatches(const std::wstring &password)
{
    std::string pw = ToUtf8(password);
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                                    BCRYPT_ALG_HANDLE_HMAC_FLAG)))
        return false;
    UCHAR key[32] = {};
    NTSTATUS st = BCryptDeriveKeyPBKDF2(alg, reinterpret_cast<PUCHAR>(&pw[0]), (ULONG)pw.size(),
                                        (PUCHAR)kUninstallSalt, (ULONG)strlen(kUninstallSalt),
                                        kUninstallIterations, key, sizeof(key), 0);
    BCryptCloseAlgorithmProvider(alg, 0);
    SecureZeroMemory(&pw[0], pw.size());
    if (!BCRYPT_SUCCESS(st))
        return false;

    char hex[65];
    for (int i = 0; i < 32; ++i)
        sprintf_s(hex + i * 2, 3, "%02x", key[i]);
    SecureZeroMemory(key, sizeof(key));
    return strcmp(hex, kUninstallHash) == 0;
}

INT_PTR CALLBACK PasswordDlgProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        SetTimer(dlg, 1, 2 * 60 * 1000, nullptr); // nobody answers: cancel
        SetForegroundWindow(dlg);
        SetFocus(GetDlgItem(dlg, IDC_PASSWORD));
        return FALSE;
    case WM_TIMER:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK)
        {
            auto *out = reinterpret_cast<std::wstring *>(GetWindowLongPtrW(dlg, DWLP_USER));
            wchar_t buf[256] = {};
            GetDlgItemTextW(dlg, IDC_PASSWORD, buf, ARRAYSIZE(buf));
            *out = buf;
            SecureZeroMemory(buf, sizeof(buf));
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL)
        {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/// Always asks in a dialog: a password passed on a command line is never accepted, so the
/// uninstall needs someone at the PC who types it (Control Panel, Settings or msiexec alike).
int CheckUninstallPassword()
{
    const wchar_t *title = L"FaceRecognitionObjectDetection";
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        std::wstring typed;
        if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PASSWORD), nullptr,
                            PasswordDlgProc, reinterpret_cast<LPARAM>(&typed)) != IDOK)
            break;
        bool ok = PasswordMatches(typed);
        SecureZeroMemory(&typed[0], typed.size() * sizeof(wchar_t));
        if (ok)
            return 0;
        if (attempt < 2)
            MessageBoxW(nullptr, L"Incorrect password. Try again.", title,
                        MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    }
    MessageBoxW(nullptr, L"Incorrect or no password: uninstall cancelled.", title,
                MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    return 1;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring mode = (argv && argc > 1) ? argv[1] : L"";

    int rc = 0;
    if (mode == L"--check-uninstall-password")
        rc = CheckUninstallPassword();
    else if (mode == L"--stop")
        rc = Stop(argc > 2 && std::wstring(argv[2]) == L"--remove-task");
    else
        rc = Supervise(mode == L"--start");

    if (argv)
        LocalFree(argv);
    return rc;
}
