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
#define CAMERA_INDEX (uint8_t)0 ///< Preferred camera index; only used when it points to an allowed camera

// Camera allow-list: loaded at runtime from camera_policy.json (see CameraPolicy.hpp),
// so it can be changed without rebuilding. A missing/invalid file allows any camera.
// Example: camera_policy.example.json in the project root.

// Detection Thresholds
#define WRONG_USER_THRESHOLD (uint16_t)15   ///< Number of wrong user detections before action
#define NO_FACE_THRESHOLD (uint16_t)4       ///< Number of no-face detections before action
#define SPOOF_IMAGE_THRESHOLD (uint16_t)30  ///< Number of spoof detections before action
#define CABLE_REMOVED_THRESHOLD (uint16_t)5 ///< Number of cable removal detections before action

// Camera Settings
#define CAMERA_FPS (double)0.0                    ///< Frames per second (0.0 = use camera default)
#define CAMERA_BRIGHTNESS (double)0.0             ///< Brightness level (0.0 = use camera default)
#define CAMERA_CONTRAST (double)0.0               ///< Contrast level (0.0 = use camera default)
#define CAMERA_SATURATION (double)0.0             ///< Saturation level (0.0 = use camera default)
#define CAMERA_RESOLUTION (image_resolution_t) HD ///< Default resolution (SD = 640x480)
