/**
 * @file Datatypes.hpp
 * @brief Common data types and enumerations for the Face Recognition system
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 * 
 * This file contains all common data types, enumerations, and structures used
 * throughout the Face Recognition Object Detection system. It provides type-safe
 * definitions for function return statuses, camera settings, system actions,
 * and communication states.
 */

#ifndef DATATYPES_HPP
#define DATATYPES_HPP
#include <functional>
#include <cstdint>
#include <vector>
#include <string>
#include <map>
#include <atomic>
#include <nlohmann/json.hpp>

/**
 * @brief Enum to represent the status of a function.
 *
 * This enum defines the possible return values of functions indicating whether
 * the function completed successfully or encountered an error.
 */
typedef enum fun_status : uint8_t
{
    FUN_ERROR = 0, ///< Function encountered an ERROR
    FUN_OK,        ///< Function executed successfully
} fun_status_t;

/**
 * @brief Enum to represent different image resolution options.
 *
 * This enum defines the available resolutions for the camera feed or image.
 */
typedef enum image_resolution : uint8_t
{
    NULL_RES=0,
    SD,      ///< Standard Definition (640x480)
    HD,     ///< High Definition (1280x720)
    FHD    ///< Full High Definition (1920x1080)
} image_resolution_t;

/**
 * @brief Struct to hold image properties.
 *
 * This struct contains the various properties related to the camera image such as:
 * - FPS (frames per second)
 * - Brightness
 * - Contrast
 * - Saturation
 * - Resolution
 */
typedef struct image_properties
{
    double Image_FPS;                          ///< Frames per second for the camera feed
    double Image_Brightness;                   ///< Brightness level of the image
    double Image_Contrast;                     ///< Contrast level of the image
    double Image_Saturation;                   ///< Saturation level of the image
    image_resolution_t Image_Frame_Resolution; ///< Resolution setting for the image (SD, HD, FHD)
} image_properties_t;

/**
 * @brief Enumeration for camera operational status
 * @details Defines the possible states of camera operation
 */
typedef enum camera_status : uint8_t
{
    CAMERA_CLOSE,  ///< Camera is closed/not operational
    CAMERA_OPEN,   ///< Camera is open and operational
} camera_status_t;

/**
 * @brief Enumeration for system security actions
 * @details Defines the types of security actions that can be triggered by the system
 */
typedef enum actions : uint8_t
{
    NO_ACTION = 0,           ///< No action required
    ACTION_LOCK_SCREEN = 1,  ///< Lock the user's screen
    ACTION_SIGN_OUT = 2,     ///< Sign out the current user
    ACTION_WARNING = 3,      ///< Display a warning message
    ACTION_ERROR = 4         ///< Display an error message
} action_t;

/**
 * @brief Enumeration for action trigger reasons
 * @details Defines the specific reasons why a security action was triggered
 */
typedef enum reasons : uint8_t
{
    REASON_EMPTY = 0,                        ///< No specific reason
    REASON_PHONE_DETECTION = 1,              ///< Mobile phone detected in frame
    REASON_CABLE_REMOVE = 2,                 ///< Camera/ethernet cable was removed
    REASON_CAMERA_NOT_ATTACH = 3,            ///< Camera device not connected
    REASON_CONNECT_TO_INTERNET = 4,          ///< Internet connection issue
    REASON_SPOOF_IMAGE = 5,                  ///< Spoofing attempt detected (photo/video)
    REASON_WRONG_USER = 6,                   ///< Unauthorized user detected
    REASON_NO_FACE = 7,                      ///< No face detected in frame
    REASON_BLOCKED_CLIENT = 8,               ///< Client has been blocked
    REASON_PAUSED_CLIENT = 9,                ///< Client is in paused state
    REASON_RESUME_CLIENT = 10,               ///< Client is resuming operation
    REASON_CLIENT_NOT_AVAILABLE = 11,        ///< Client service unavailable
    REASON_CANNOT_CONNECT_TO_SERVER = 12,    ///< Server connection failure
    REASON_CANNOT_START_CAMERA = 13,         ///< Camera initialization failure
    REASON_UNAUTHORIZED_CAMERA = 14,         ///< A camera other than the allowed one is present
} reasons_t;

/**
 * @brief Enumeration for message reception status
 * @details Indicates whether a message has been received from the server
 */
typedef enum receive_status : uint8_t
{
    MESSAGE_RECEIVE = 0,      ///< Message has been received
    MESSAGE_NOT_RECEIVE,      ///< No message received
} receive_status_t;

/**
 * @brief Enumeration for WebSocket connection status
 * @details Defines the current state of the WebSocket connection
 */
typedef enum connection_status : uint8_t
{
    NOT_CONNECTED = 0,    ///< Not connected to server
    CONNECTION_FAIL,      ///< Connection attempt failed
    CONNECTION_CLOSE,     ///< Connection was closed
    CONNECTION_OPEN       ///< Connection is active and open
} connection_status_t;

/**
 * @brief Enumeration for boolean flag status
 * @details Simple binary flag representation for atomic boolean operations
 */
typedef enum flag_status : uint8_t
{
    UNSET = 0,  ///< Flag is not set (false)
    SET = 1     ///< Flag is set (true)
} flag_status_t;


#endif // DATATYPES_HPP