/**
 * @file ClientResilience.cpp
 * @brief Implementation of ClientResilience.hpp
 */

#include "ClientResilience.hpp"

#ifdef _WIN32
#include "Resilience.hpp"

#include <shellapi.h>

#include <atomic>
#include <cstring>
#include <thread>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

using namespace resil;

namespace
{
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT ID_ABOUT = 1;
const wchar_t *kTitle = L"FaceRecognitionObjectDetection";

std::atomic<bool> g_sessionEnding{false};
UINT g_taskbarCreated = 0;

void AddTrayIcon(HWND hwnd)
{
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32518)); // IDI_SHIELD (the client is not built with UNICODE)
    wcscpy_s(nid.szTip, L"FaceRecognitionObjectDetection - protection active");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == g_taskbarCreated && g_taskbarCreated != 0)
    {
        AddTrayIcon(hwnd); // Explorer restarted
        return 0;
    }
    switch (msg)
    {
    case WM_TRAY:
        if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU)
        {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, ID_ABOUT, L"About");
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (cmd == ID_ABOUT)
                MessageBoxW(hwnd, L"FaceRecognitionObjectDetection client by Mirando.\nThis program protects this session and cannot be closed.",
                            kTitle, MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    case WM_CLOSE:
        return 0; // closing from the UI does nothing
    case WM_QUERYENDSESSION:
        return TRUE; // never block sign out (the client itself signs users out)
    case WM_ENDSESSION:
        if (wp)
        {
            g_sessionEnding = true;
            if (lp & ENDSESSION_CLOSEAPP) // Restart Manager asked us to close
                ExitProcess(0);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void TrayThread()
{
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc = {};
    wc.lpfnWndProc = TrayWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Mirando.FRClient.Tray";
    RegisterClassW(&wc);
    // Top-level (not message-only) so it receives TaskbarCreated and end-session; never shown
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kTitle, WS_POPUP, 0, 0, 0, 0,
                                nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
        return;
    AddTrayIcon(hwnd);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

/// Waits on the stop event and, when guarded, keeps the guard running.
void WatchThread(bool guarded)
{
    HANDLE stop = OpenStopEvent();
    const std::wstring guardPath = ExeDir() + kGuardExe;

    while (true)
    {
        HANDLE guard = nullptr;
        if (guarded && !g_sessionEnding && FileExists(guardPath) && !IsInstallerRunning())
        {
            guard = FindProcessInSession(guardPath);
            if (!guard)
                guard = Launch(guardPath, L""); // the new guard adopts this client
        }

        bool stopRequested = false;
        if (guard)
        {
            HANDLE hs[2] = {guard, stop};
            DWORD r = WaitForMultipleObjects(stop ? 2 : 1, hs, FALSE, INFINITE);
            CloseHandle(guard);
            stopRequested = (r == WAIT_OBJECT_0 + 1);
        }
        // Guard exited (or none to watch): pause, still honouring the stop event
        if (!stopRequested && stop)
            stopRequested = WaitForSingleObject(stop, kRestartDelayMs) == WAIT_OBJECT_0;
        else if (!stop)
            Sleep(kRestartDelayMs);

        if (stopRequested)
        {
            Trace(L"Stop requested by the installer: exiting");
            ExitProcess(0);
        }
    }
}
} // namespace

namespace client_resilience
{
bool Start(int argc, char **argv)
{
    // Intentionally leaked: held for the life of the process
    CreateMutexW(nullptr, FALSE, kClientMutex);
    if (GetLastError() == ERROR_ALREADY_EXISTS)
        return false;

    bool guarded = false;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--guarded") == 0)
            guarded = true;

    HANDLE stop = OpenStopEvent();
    if (stop && WaitForSingleObject(stop, 0) == WAIT_OBJECT_0)
        return false; // being stopped by the installer
    if (stop)
        CloseHandle(stop);

    std::thread(TrayThread).detach();
    std::thread(WatchThread, guarded).detach();
    return true;
}
} // namespace client_resilience

#else

namespace client_resilience
{
bool Start(int, char **) { return true; }
} // namespace client_resilience

#endif
