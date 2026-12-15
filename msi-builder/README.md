# FaceRecognitionObjectDetection — per-user MSI (WiX v4)

Installs the client **for the current user only**. There is no UAC prompt, no service, no HKLM write and no custom-action DLL.

| | |
|---|---|
| ProductName | `FaceRecognitionObjectDetection` |
| Manufacturer | `Mirando` |
| ProductVersion | `1.0.0` |
| ProductCode | `{6ED2AAB5-7ECE-48B8-8462-BB3BE94906EF}`: fixed for this version; a new version needs a new ProductCode |
| Install folder | `%LOCALAPPDATA%\Programs\Mirando\FaceRecognitionObjectDetection` (`APPDIR` / `INSTALLFOLDER`) |
| Autostart | `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` → `FaceRecognitionObjectDetection_x32` = `"…\ClientL3Guard.exe"` |
| Startup folder | `StartupFolder` shortcut → `ClientL3Guard.exe` |
| Backstop | Per-user scheduled task `Mirando FaceRecognitionObjectDetection Guard <SID>`, every minute |
| UpgradeCode | `{AD1FEF89-3FDB-4F3A-B616-A8197D2E1863}`: the same as 1.0.0 and 1.0.5. **Never change it.** |
| Upgrade behavior | Same `UpgradeCode` versions `0.0.1 .. 1.0.0` are removed on install; a newer version blocks this one. To update: same `UpgradeCode`, higher `ProductVersion`, new `ProductCode`. |

The original 1.0.0 package was built with Advanced Installer 21.3.1. This repository
builds the equivalent per-user package with WiX v4 and ships the x64 VC++ runtime
app-local (`bin\msvcp140.dll`, `vcruntime140*.dll`, `concrt140.dll`) instead of chaining
the system-wide x86/x64 VC++ redistributables, because a per-user install has no elevation.

## How it stays running

```
logon → Run key → ClientL3Guard.exe ──starts/adopts──► Client_L3.exe --guarded
                    ▲  restarts the client ~3 s after it exits   │
                    └──── the client restarts the guard ~3 s after it exits
task (every 1 min) → ClientL3Guard.exe (exits at once if one already runs)
```

- The client is a windowless (GUI-subsystem) app with a tray icon. The tray menu has no Exit item.
- Killing the client or the guard alone: it is restarted within about 3 s.
- Killing both (for example "End process tree"): the task restarts them within 1 minute.
- If the client crashes right after start, the restart delay backs off up to 60 s.
- Nothing is restarted while the session ends (sign out or shutdown), while a Windows Installer installation is running, or after the installer has stopped the client.

## Installer steps (all plain MSI EXE custom actions running `ClientL3Guard.exe`)

| Step | When | What |
|---|---|---|
| `--check-uninstall-password` | Uninstall only (not upgrades) | Asks for the password. A wrong password or cancel aborts the uninstall. |
| `--stop [--remove-task]` | Before `InstallValidate` on repair, upgrade or uninstall | Stops the guard and client of any version. On uninstall it also deletes the task. |
| `--start` | After `InstallFinalize` on install, upgrade or repair | Starts the guard, which starts the client. |

The uninstall password is checked against a PBKDF2-SHA256 hash compiled into the guard (`src/guard/Guard.cpp`, `kUninstallHash`). The plaintext password is not stored anywhere. To change the password, regenerate the hash with the PowerShell snippet in that comment.

## Build

```powershell
cmake --preset Win_x64-release
cmake --build build/Win_x64-release --config Release --target Client_L3 ClientL3Guard
msi-builder\scripts\build.ps1          # → msi-builder\ClientL3Setup.msi
```

`build.ps1` copies both executables and the app-local VC++ runtime (from Visual Studio's redist folder) into `msi-builder\bin\`, then runs `wix build`. It needs the WiX v4 CLI and `WixToolset.UI.wixext`.

For each release, raise `ProductVersion` in `src/Variables.wxi` and the version info in `src/guard/Guard.rc`.

## Install / uninstall

```powershell
msiexec /i ClientL3Setup.msi                                  # interactive, no UAC
msiexec /i ClientL3Setup.msi /qn                              # silent
msiexec /x ClientL3Setup.msi                                  # asks for the password
```

The uninstall password is **always typed in the guard's dialog**, whether you start from Control Panel, Settings → Apps or `msiexec`, `/qn` included. It cannot be passed on the command line. A wrong password, Cancel, or no answer within 2 minutes cancels the uninstall.


## Limits

- **Per-user installs.** The user owns their own files, HKCU and tasks. This setup prevents accidental closing and casual uninstalling, not a determined user. Such a user can disable the Run value or the task and then kill both processes.
- **Earlier versions are always removed:**
  - **Per-user (this user):** the MSI's major upgrade removes them during install.
  - **Per-machine (for example 1.0.0):** Windows Installer can't upgrade across install contexts. Right after install, the guard closes the old version's processes and runs `msiexec /x {old ProductCode} /qb` with a **UAC prompt**. That uninstall needs administrator approval. If the prompt is declined, the old version stays until the MSI is installed or repaired again.
- **VC++ runtime.** It is deployed next to the exe, so Windows Update does not service it. Ship a new MSI to update it.
