/**
 * @file WarningPopup.cpp
 * @brief Implementation of WarningPopup
 *
 * Windows: a topmost MessageBox on a detached thread. A thread-local CBT hook
 *          captures the box's HWND so Close() can post WM_CLOSE to it.
 * Linux:   a `zenity --warning` child process, terminated by Close().
 *
 * Every popup closes itself after POPUP_MAX_SECONDS.
 */

#include "WarningPopup.hpp"
#include "Logger.hpp"

#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace
{
/// Longest time a popup stays on screen before it closes itself
constexpr unsigned POPUP_MAX_SECONDS = 5;
} // namespace

#ifdef _WIN32

struct WarningPopup::State
{
    std::mutex m;
    HWND hwnd = nullptr;
    bool close_requested = false;
    bool done = false;
};

namespace
{
thread_local WarningPopup::State *tls_popup_state = nullptr;

std::wstring Utf8ToWide(const std::string &s)
{
    if (s.empty())
        return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], len);
    return w;
}

/// Closes the MessageBox once it has been on screen for POPUP_MAX_SECONDS.
VOID CALLBACK PopupTimeoutProc(HWND hwnd, UINT, UINT_PTR id, DWORD)
{
    KillTimer(hwnd, id);
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

/// Captures the MessageBox window when it is first activated.
LRESULT CALLBACK PopupCbtProc(int code, WPARAM wParam, LPARAM lParam)
{
    if (code == HCBT_ACTIVATE && tls_popup_state)
    {
        std::lock_guard<std::mutex> lock(tls_popup_state->m);
        if (!tls_popup_state->hwnd)
        {
            tls_popup_state->hwnd = (HWND)wParam;
            SetTimer(tls_popup_state->hwnd, 1, POPUP_MAX_SECONDS * 1000, PopupTimeoutProc);
            // Close() raced with creation: close as soon as the box exists.
            if (tls_popup_state->close_requested)
                PostMessageW(tls_popup_state->hwnd, WM_CLOSE, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}

void RunPopup(std::shared_ptr<WarningPopup::State> st, std::wstring title, std::wstring text)
{
    tls_popup_state = st.get();
    HHOOK hook = SetWindowsHookExW(WH_CBT, PopupCbtProc, nullptr, GetCurrentThreadId());

    bool skip;
    {
        std::lock_guard<std::mutex> lock(st->m);
        skip = st->close_requested;
    }
    if (!skip)
    {
        MessageBoxW(nullptr, text.c_str(), title.c_str(),
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND | MB_SYSTEMMODAL |
                        MB_RTLREADING | MB_RIGHT); // Arabic text: right-to-left
    }

    if (hook)
        UnhookWindowsHookEx(hook);
    tls_popup_state = nullptr;

    std::lock_guard<std::mutex> lock(st->m);
    st->hwnd = nullptr;
    st->done = true;
}

void RequestClose(WarningPopup::State &st)
{
    std::lock_guard<std::mutex> lock(st.m);
    st.close_requested = true;
    if (st.hwnd)
        PostMessageW(st.hwnd, WM_CLOSE, 0, 0);
}
} // namespace

#else // Linux / POSIX

struct WarningPopup::State
{
    std::mutex m;
    pid_t pid = -1;
    bool close_requested = false;
    bool done = false;
};

namespace
{
void RunPopup(std::shared_ptr<WarningPopup::State> st, std::string title, std::string text)
{
    // Build argv before fork: only async-signal-safe calls are allowed in the child.
    std::string title_arg = "--title=" + title;
    std::string text_arg = "--text=" + text;
    std::string timeout_arg = "--timeout=" + std::to_string(POPUP_MAX_SECONDS);
    char *const argv[] = {(char *)"zenity", (char *)"--warning", (char *)title_arg.c_str(),
                          (char *)text_arg.c_str(), (char *)timeout_arg.c_str(), nullptr};

    pid_t pid = fork();
    if (pid == 0)
    {
        execvp("zenity", argv);
        _exit(127);
    }
    if (pid < 0)
    {
        DEBUG_LOG("WarningPopup: fork failed");
        std::lock_guard<std::mutex> lock(st->m);
        st->done = true;
        return;
    }

    {
        std::lock_guard<std::mutex> lock(st->m);
        st->pid = pid;
        if (st->close_requested)
            kill(pid, SIGTERM);
    }

    int status = 0;
    waitpid(pid, &status, 0);

    std::lock_guard<std::mutex> lock(st->m);
    st->pid = -1;
    st->done = true;
}

void RequestClose(WarningPopup::State &st)
{
    std::lock_guard<std::mutex> lock(st.m);
    st.close_requested = true;
    if (st.pid > 0)
        kill(st.pid, SIGTERM);
}
} // namespace

#endif

WarningPopup::WarningPopup(std::string title, std::string text)
    : att_title(std::move(title)), att_text(std::move(text))
{
}

WarningPopup::~WarningPopup()
{
    Close();
}

void WarningPopup::Show()
{
    std::lock_guard<std::mutex> lock(att_mutex);
    if (att_state)
    {
        std::lock_guard<std::mutex> state_lock(att_state->m);
        if (!att_state->done)
            return; // already on screen
    }

    att_state = std::make_shared<State>();
    DEBUG_LOG("WarningPopup: show");
#ifdef _WIN32
    std::thread(RunPopup, att_state, Utf8ToWide(att_title), Utf8ToWide(att_text)).detach();
#else
    std::thread(RunPopup, att_state, att_title, att_text).detach();
#endif
}

void WarningPopup::Close()
{
    std::lock_guard<std::mutex> lock(att_mutex);
    if (!att_state)
        return;
    DEBUG_LOG("WarningPopup: close");
    RequestClose(*att_state);
    att_state.reset();
}

void WarningPopup::SetText(const std::string &text)
{
    std::lock_guard<std::mutex> lock(att_mutex);
    att_text = text;
#ifdef _WIN32
    if (!att_state)
        return;
    HWND hwnd;
    {
        std::lock_guard<std::mutex> state_lock(att_state->m);
        hwnd = att_state->hwnd;
    }
    // 0xFFFF is the id of the MessageBox's text control
    if (hwnd)
        SetDlgItemTextW(hwnd, 0xFFFF, Utf8ToWide(text).c_str());
#endif
}
