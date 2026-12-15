/**
 * @file Resilience.hpp
 * @brief Shared by Client_L3.exe and ClientL3Guard.exe: names and process helpers for
 *        the mutual restart watch (Windows only).
 *
 * The guard keeps the client running and the client keeps the guard running. Neither
 * restarts the other while the stop event is set (the installer is stopping them), while
 * the session is ending, or while a Windows Installer installation is in progress.
 */

#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>

namespace resil
{
constexpr const wchar_t *kClientExe = L"Client_L3.exe";
constexpr const wchar_t *kGuardExe = L"ClientL3Guard.exe";
constexpr const wchar_t *kClientMutex = L"Local\\Mirando.FRClient.Client";
constexpr const wchar_t *kGuardMutex = L"Local\\Mirando.FRClient.Guard";
/// Task of the 1.0.5 installer: deleted on stop so it cannot start an old guard
constexpr const wchar_t *kLegacyTaskName = L"FaceRecognitionObjectDetectionGuard";
/// Delay before restarting a process that exited
constexpr DWORD kRestartDelayMs = 3000;

/// String SID of the user running this process, e.g. "S-1-5-21-..."
std::wstring UserSid();
/// Per-user stop event, the same name in every session of that user
std::wstring StopEventName();
/// Name of the per-user backstop task in the Task Scheduler root folder
std::wstring BackstopTaskName();

/// Opens (or creates) the manual-reset stop event; nullptr if it cannot
HANDLE OpenStopEvent();
/// true while a Windows Installer installation is running (the _MSIExecute mutex)
bool IsInstallerRunning();

/// Folder of this exe, with a trailing backslash
std::wstring ExeDir();
bool FileExists(const std::wstring &path);

/// Finds a process in this session whose image is exactly `fullPath`.
/// Returns a handle with SYNCHRONIZE access, or nullptr.
HANDLE FindProcessInSession(const std::wstring &fullPath);

/// Starts `path` with `args`, working directory = its folder.
/// Returns the process handle (caller closes it), or nullptr.
HANDLE Launch(const std::wstring &path, const std::wstring &args);

/// Debug output, visible with DebugView
void Trace(const std::wstring &msg);
} // namespace resil

#endif // _WIN32
