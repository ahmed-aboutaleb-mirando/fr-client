#ifndef CAMERA_POLICY_HPP
#define CAMERA_POLICY_HPP

/**
 * @file CameraPolicy.hpp
 * @brief Runtime allow-list of camera models, loaded from a JSON file and hot-reloaded.
 *
 * The policy file is looked up in this order:
 *   1. the path in the MIRANDO_CAMERA_POLICY environment variable (if set);
 *   2. %ProgramData%\Mirando\camera_policy.json (Windows) or
 *      /etc/mirando/camera_policy.json (Linux);
 *   3. camera_policy.json next to the executable.
 *
 * If no policy file exists, or it cannot be parsed, every camera is allowed
 * (fail-open) so a missing file never bricks a machine.
 *
 * Example:
 * @code
 * {
 *   "allow_any_camera": false,
 *   "allowed_cameras": [
 *     { "name": "Webcam UC300", "hardware_id": "USB\\VID_2E03&PID_2205&MI_00" },
 *     { "name": "Spare", "vendor_id": "1234", "product_id": "5678" }
 *   ]
 * }
 * @endcode
 * Set "allow_any_camera": true to disable filtering.
 */

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct ALLOWED_CAMERA
{
    uint16_t vendor_id = 0;  ///< USB vendor ID (e.g. 0x2E03)
    uint16_t product_id = 0; ///< USB product ID (e.g. 0x2205)
    std::string name;        ///< Optional human-readable label
};

struct CAMERA_POLICY_SNAPSHOT
{
    bool allow_any = true;                ///< True: no filtering (also the fail-open default)
    bool loaded_from_file = false;        ///< True when the values came from a parsed policy file
    std::string source_path;              ///< File that was read, or the expected path when missing
    std::vector<ALLOWED_CAMERA> allowed;  ///< Cameras accepted when allow_any is false
};

class CAMERA_POLICY
{
public:
    /// Process-wide policy (thread-safe).
    static CAMERA_POLICY &Instance();

    /**
     * @brief Returns the current policy, reloading the file when due (every 2 seconds).
     */
    CAMERA_POLICY_SNAPSHOT Snapshot();

    /**
     * @brief Forces an immediate reload (used by tests and after deploying a new file).
     */
    void ReloadNow();

    /**
     * @brief Checks a Windows/DirectShow device interface path against a policy snapshot.
     * @param device_path e.g. \\?\usb#vid_2e03&pid_2205&mi_00#...
     */
    static bool IsDevicePathAllowed(const std::string &device_path,
                                    const CAMERA_POLICY_SNAPSHOT &policy);

private:
    CAMERA_POLICY() = default;
    CAMERA_POLICY(const CAMERA_POLICY &) = delete;
    CAMERA_POLICY &operator=(const CAMERA_POLICY &) = delete;

    /// Loads or reloads the file. Caller holds att_mutex.
    void RefreshLocked();

    static constexpr int RELOAD_INTERVAL_SECONDS = 2;

    std::mutex att_mutex;
    CAMERA_POLICY_SNAPSHOT att_snapshot; ///< Fail-open until the first file is read
    bool att_refreshed_once = false;
    std::chrono::steady_clock::time_point att_last_refresh;
    std::string att_last_log; ///< Avoids repeating the same policy log line every poll
};

#endif // CAMERA_POLICY_HPP
