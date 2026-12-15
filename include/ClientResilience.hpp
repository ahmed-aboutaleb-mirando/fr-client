/**
 * @file ClientResilience.hpp
 * @brief Client side of the restart watch: single instance, tray icon, guard watch.
 *
 * - The tray icon has no Exit item; its hidden window ignores WM_CLOSE and never
 *   blocks sign out or shutdown.
 * - The client exits when the installer sets the stop event.
 * - Started with --guarded (by ClientL3Guard.exe), the client restarts the guard
 *   ~3 s after it exits, so killing either process alone does not stop protection.
 */

#pragma once

namespace client_resilience
{
/// Call first in main(). Returns false if the client already runs in this session
/// (the caller should exit). Starts the tray icon and the guard/stop watch.
bool Start(int argc, char **argv);
} // namespace client_resilience
