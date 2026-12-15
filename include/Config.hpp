/**
 * @file Config.hpp
 * @brief Configuration constants and default values for the Face Recognition system
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 *
 * This file contains all configuration constants used throughout the application.
 * These values define default settings for camera operations, server connections,
 * thresholds for face recognition decisions, and system behavior parameters.
 */

#pragma once
#include "Datatypes.hpp"

// Server Configuration
#define SERVER_ADDRESS std::string("200.100.100.145:8000") ///< Default server IP address (empty for local testing)
#define DEFAULT_SERVER_DNS std::string("0.0.0.0")          ///< Default DNS server address

// Camera Configuration
#define CAMERA_INDEX (uint8_t)0 ///< Default camera index (0 = primary camera)

// Camera Allowlist (see CameraAllowlist.hpp)
// Only this USB camera may be present: Webcam UC300, hardware ID USB\VID_2E03&PID_2205&MI_00.
// Lowercase hex, as in the device interface path.
#define CAMERA_ALLOWED_VID L"2e03" ///< USB vendor ID of the allowed camera
#define CAMERA_ALLOWED_PID L"2205" ///< USB product ID of the allowed camera
#define CAMERA_ALLOWED_MI L"00"    ///< USB interface number of its video function
/// true: any other camera (or the allowed one twice) signs the user out, and only the allowed
/// camera is opened. false: report-only, violations are only logged and the camera is
/// chosen as before; use it to find false positives on a pilot group before enforcing.
#define CAMERA_ALLOWLIST_ENFORCE true

// Network cable check (Check_EthernetRemoved)
/// false: the LAN cable check is off; it never reports REASON_CABLE_REMOVE. It matched an
/// adapter by DNS "0.0.0.0", which a disconnected adapter with an IPv6 DNS entry also gives,
/// so PCs with no Ethernet in use were signed out for "cable removed".
#define ETHERNET_CHECK_ENABLE true

// Detection Thresholds
#define WRONG_USER_THRESHOLD (uint16_t)30   ///< Number of wrong user detections before action
#define NO_FACE_THRESHOLD (uint16_t)4       ///< Number of no-face detections before action
#define SPOOF_IMAGE_THRESHOLD (uint16_t)30  ///< Number of spoof detections before action
#define CABLE_REMOVED_THRESHOLD (uint16_t)5 ///< Number of cable removal detections before action

// Camera Settings
#define CAMERA_FPS (double)0.0                    ///< Frames per second (0.0 = use camera default)
#define CAMERA_BRIGHTNESS (double)0.0             ///< Brightness level (0.0 = use camera default)
#define CAMERA_CONTRAST (double)0.0               ///< Contrast level (0.0 = use camera default)
#define CAMERA_SATURATION (double)0.0             ///< Saturation level (0.0 = use camera default)
#define CAMERA_RESOLUTION (image_resolution_t) HD ///< Default resolution (SD = 640x480)