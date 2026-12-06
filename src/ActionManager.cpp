/**
 * @file ActionManager.cpp
 * @brief Implementation of the ActionManager class for handling system security actions
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 * 
 * This file contains the implementation of all ActionManager methods that handle
 * system security actions based on face recognition results. It manages thresholds
 * for various detection scenarios and triggers appropriate system responses.
 */

#include "ActionManager.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#ifdef __linux__
#include <cstdlib>
#endif
#include <unistd.h>
#include <pwd.h>
#endif
#include "Logger.hpp"

/**
 * @brief Default constructor for ActionManager.
 * Initializes all threshold values to 0.
 */
ActionManager::ActionManager() : att_lock_screen_wrong_user_threshold(0), att_lock_screen_no_face_threshold(0), att_signed_out_spoof_image_threshold(0),att_error_cable_remove_threshold(0),
                                 att_lock_screen_wrong_user_accumulated(0), att_lock_screen_no_face_accumulated(0), att_signed_out_spoof_image_accumulated(0),att_error_cable_remove_accumulated(0)
{
    // Initialize thresholds to 0
}

/**
 * @brief Parameterized constructor for ActionManager.
 * Initializes threshold values based on provided parameters.
 * @param lock_screen_wrong_user_threshold Threshold for wrong user attempts.
 * @param lock_screen_no_face_threshold Threshold for no face detection attempts.
 * @param signed_out_spoof_image_threshold Threshold for spoof image detection attempts.
 */
ActionManager::ActionManager(uint16_t lock_screen_wrong_user_threshold, uint16_t lock_screen_no_face_threshold, uint16_t signed_out_spoof_image_threshold,uint16_t error_cable_remove_threshold)
    : att_lock_screen_wrong_user_threshold(lock_screen_wrong_user_threshold),
      att_lock_screen_no_face_threshold(lock_screen_no_face_threshold),
      att_signed_out_spoof_image_threshold(signed_out_spoof_image_threshold),
      att_error_cable_remove_threshold(error_cable_remove_threshold),
      att_lock_screen_wrong_user_accumulated(0),
      att_lock_screen_no_face_accumulated(0),
      att_signed_out_spoof_image_accumulated(0),
      att_error_cable_remove_accumulated(0)
{
    // Initialize thresholds with provided values
}

/**
 * @brief Takes decision based on the action message.
 * Parses the JSON action message and calls the appropriate action method.
 * @param action_message JSON string containing the action and reason.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::TakeDecisionAction(std::string action_message)
{
    fun_status_t local_fun_statuse = FUN_OK;
    std::lock_guard<std::mutex> lock(att_action_mutex);
    action_t action;
    reasons_t reason;
    try
    {
        // Parse the JSON action message; a malformed message must not take down the
        // WebSocket event-loop thread with an uncaught exception.
        nlohmann::json action_message_json = nlohmann::json::parse(action_message);
        action = (action_t)action_message_json.at("action").get<int>();
        reason = (reasons_t)action_message_json.at("reason").get<int>();
    }
    catch (const nlohmann::json::exception &e)
    {
        DEBUG_LOG(std::string("Ignoring malformed action message: ") + e.what());
        return FUN_ERROR;
    }
    DEBUG_LOG("new action received");

    // Determine the action type and call the corresponding method
    switch (action)
    {
    case actions::ACTION_LOCK_SCREEN:
        local_fun_statuse = ActionLockScreen(reason);
        break;
    case actions::ACTION_SIGN_OUT:
        local_fun_statuse = ActionSignedOut(reason);
        break;
    case actions::ACTION_WARNING:
        local_fun_statuse = ActionWarning(reason);
        break;
    case actions::ACTION_ERROR:
        local_fun_statuse = ActionError(reason);
        break;
    case actions::NO_ACTION:
        local_fun_statuse = NoAction(reason);
        break;
    default:
        local_fun_statuse = FUN_ERROR;
        break;
    }
    return local_fun_statuse;
}

/**
 * @brief Sets the threshold for wrong user attempts.
 * @param lock_screen_wrong_user_threshold New threshold value.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::SetLockScreenWrongUserThreshold(uint16_t lock_screen_wrong_user_threshold)
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Set the threshold for wrong user attempts
    att_lock_screen_wrong_user_threshold = lock_screen_wrong_user_threshold;
    return local_fun_statuse;
}

/**
 * @brief Sets the threshold for no face detection attempts.
 * @param lock_screen_no_face_threshold New threshold value.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::SetLockScreenNoFaceThreshold(uint16_t lock_screen_no_face_threshold)
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Set the threshold for no face detection attempts
    att_lock_screen_no_face_threshold = lock_screen_no_face_threshold;
    return local_fun_statuse;
}

/**
 * @brief Sets the threshold for spoof image detection attempts.
 * @param signed_out_spoof_image_threshold New threshold value.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::SetSignedOutSpoofImageThreshold(uint16_t signed_out_spoof_image_threshold)
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Set the threshold for spoof image detection attempts
    att_signed_out_spoof_image_threshold = signed_out_spoof_image_threshold;
    return local_fun_statuse;
}

/*++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++*/
/*____________________________________________________________________________________________________________________________________________________________________*/

/* System Actions*/

/**
 * @brief Handles the lock screen action based on the reason.
 * Calls the appropriate reason handler.
 * @param reason Reason for the lock screen action.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ActionLockScreen(reasons_t reason)
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Determine the reason for lock screen action and call the corresponding method
    switch (reason)
    {
    case reasons::REASON_WRONG_USER:
        local_fun_statuse = ReasonWrongUser();
        break;
    case reasons::REASON_NO_FACE:
        local_fun_statuse = ReasonNoFace();
        break;
    default:
        local_fun_statuse = FUN_ERROR;
        break;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the sign out action based on the reason.
 * Calls the appropriate reason handler.
 * @param reason Reason for the sign out action.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ActionSignedOut(reasons_t reason)
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Determine the reason for sign out action and call the corresponding method
    switch (reason)
    {
    case reasons::REASON_PHONE_DETECTION:
        local_fun_statuse = ReasonPhoneDetection();
        break;
    case reasons::REASON_SPOOF_IMAGE:
        local_fun_statuse = ReasonSpoofImage();
        break;
    default:
        local_fun_statuse = FUN_ERROR;
        break;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the warning action based on the reason.
 * Currently, this method does nothing.
 * @param reason Reason for the warning action.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ActionWarning(reasons_t reason)
{
    fun_status_t local_fun_statuse = FUN_OK;
    switch (reason)
    {
    case REASON_CANNOT_CONNECT_TO_SERVER:
        local_fun_statuse = ReasonCannotConnectToServer();
        break;
    case REASON_PAUSED_CLIENT:
        local_fun_statuse = ReasonPauseClient();
        break;
    case REASON_RESUME_CLIENT:
        local_fun_statuse = ReasonResumeClient();
        break;
    default:
        break;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the error action based on the reason.
 * Currently, this method does nothing.
 * @param reason Reason for the error action.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ActionError(reasons_t reason)
{
    fun_status_t local_fun_statuse = FUN_OK;
    switch (reason)
    {
    case REASON_CLIENT_NOT_AVAILABLE:
        local_fun_statuse = ReasonClientNotAvailable();
        break;
    case REASON_BLOCKED_CLIENT:
        local_fun_statuse = ReasonBlockedClient();
        break;
    case REASON_CONNECT_TO_INTERNET:
        local_fun_statuse = ReasonConnectToInternet();
        break;
    case REASON_CANNOT_START_CAMERA:
        local_fun_statuse = ReasonCannotStartCamera();
        break;
    case reasons::REASON_CAMERA_NOT_ATTACH:
        local_fun_statuse = ReasonCameraNotAttach();
        break;
    case reasons::REASON_CABLE_REMOVE:
        local_fun_statuse = ReasonCableRemove();
        break;
    default:
        break;
    }
    return local_fun_statuse;
}
/**
 * @brief Handles the error action based on the reason.
 * Currently, this method does nothing.
 * @param reason Reason for the error action.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::NoAction(reasons_t reason)
{
    fun_status_t local_fun_statuse = FUN_OK;
    DEBUG_LOG("NO_ACTION");
    switch (reason)
    {
    case REASON_EMPTY:
        ReasonEmpty();
        break;
    default:
        local_fun_statuse = FUN_ERROR;
        break;
    }
    return local_fun_statuse;
}

/*++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++*/
/*____________________________________________________________________________________________________________________________________________________________________*/

/* System Actions Reasons*/

/**
 * @brief Handles the wrong user reason.
 * Increments the accumulated wrong user attempts and locks the screen if the threshold is reached.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ReasonWrongUser()
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Increment the accumulated wrong user attempts
    DEBUG_LOG("Wrong User");
    if (att_lock_screen_wrong_user_accumulated >= att_lock_screen_wrong_user_threshold)
    {
        // If threshold is reached, attempt to lock the screen
        if (__Lock_Screen() == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Reset the accumulated attempts if successful
        // att_lock_screen_wrong_user_accumulated = 0;
    }
    else
    {
        // Otherwise, increment the attempt count
        att_lock_screen_wrong_user_accumulated++;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the no face reason.
 * Increments the accumulated no face attempts and locks the screen if the threshold is reached.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ReasonNoFace()
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Increment the accumulated no face attempts
    DEBUG_LOG("No Face");
    if (att_lock_screen_no_face_accumulated >= att_lock_screen_no_face_threshold)
    {
        // If threshold is reached, attempt to lock the screen
        if (__Lock_Screen() == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Reset the accumulated attempts if successful
        att_lock_screen_no_face_accumulated = 0;
    }
    else
    {
        // Otherwise, increment the attempt count
        att_lock_screen_no_face_accumulated++;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the phone detection reason.
 * Signs out the user.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ReasonPhoneDetection()
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Attempt to sign out the user
    DEBUG_LOG("Detect Phone");
    if (__Signed_Out() == FUN_ERROR)
    {
        local_fun_statuse = FUN_ERROR;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the spoof image reason.
 * Increments the accumulated spoof image attempts and signs out the user if the threshold is reached.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::ReasonSpoofImage()
{
    fun_status_t local_fun_statuse = FUN_OK;
    // Increment the accumulated spoof image attempts
    DEBUG_LOG("spoof Image");
    if (att_signed_out_spoof_image_accumulated >= att_signed_out_spoof_image_threshold)
    {
        // If threshold is reached, attempt to sign out the user
        if (__Signed_Out() == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Reset the accumulated attempts if successful
        att_signed_out_spoof_image_accumulated = 0;
    }
    else
    {
        // Otherwise, increment the attempt count
        att_signed_out_spoof_image_accumulated++;
    }
    return local_fun_statuse;
}

fun_status_t ActionManager::ReasonPauseClient()
{
    fun_status_t local_fun_statuse = FUN_OK;

    return local_fun_statuse;
}
fun_status_t ActionManager::ReasonResumeClient()
{
    fun_status_t local_fun_statuse = FUN_OK;

    return local_fun_statuse;
}

fun_status_t ActionManager::ReasonEmpty()
{
    fun_status_t local_fun_statuse = FUN_OK;
    DEBUG_LOG("Empty Reason");

    att_lock_screen_wrong_user_accumulated = 0;
    att_lock_screen_no_face_accumulated = 0;
    att_signed_out_spoof_image_accumulated = 0;
    att_error_cable_remove_accumulated = 0;

    return local_fun_statuse;
}
/**
 * @brief Handles the reason for cable removal.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonCableRemove()
{
    fun_status_t local_fun_statuse = FUN_OK;
    DEBUG_LOG("Cable Remove");
    // Check if the client is signed out
    if (att_error_cable_remove_accumulated >= att_error_cable_remove_threshold)
    {
        // If threshold is reached, attempt to lock the screen
        if (__Signed_Out() == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Reset the accumulated attempts if successful
        att_error_cable_remove_accumulated = 0;
    }
    else
    {
        // Otherwise, increment the attempt count
        att_error_cable_remove_accumulated++;
    }
    return local_fun_statuse;
}

/**
 * @brief Handles the reason for camera not being attached.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonCameraNotAttach()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Camera not attach");
    // Check if the client is signed out
    if (__Signed_Out() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}

/**
 * @brief Handles the reason for connecting to the internet.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonConnectToInternet()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Connected to Internet");
    // Check if the client is signed out
    if (__Signed_Out() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}

/**
 * @brief Handles the reason for not being able to connect to the server.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonCannotConnectToServer()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Can't Connect to server");
    // Lock the screen if there is an error
    if (__Lock_Screen() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}

/**
 * @brief Handles the reason for not being able to start the camera.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonCannotStartCamera()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Can't Start Camera");
    // Lock the screen if there is an error
    if (__Lock_Screen() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}

/**
 * @brief Handles the reason for the client being blocked.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonBlockedClient()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Client Blocked");
    // Lock the screen if there is an error
    if (__Lock_Screen() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}
/**
 * @brief Handles the reason for the client not being available.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t ActionManager::ReasonClientNotAvailable()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Client Not In DataBase");
    // Check if the client is signed out
    if (__Signed_Out() == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}
/*++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++*/
/*____________________________________________________________________________________________________________________________________________________________________*/

/*common Lock_Screen & Signed_Out*/

/**
 * @brief Performs the sign out operation.
 * Uses platform-specific commands to sign out the user.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::__Signed_Out()
{
    fun_status_t local_fun_statuse = FUN_OK;

    DEBUG_LOG("ActionSignedOut");
#ifdef RELEASE_MODE
#ifdef _WIN32
    // Attempt to log off the user on Windows
    if (!ExitWindowsEx(EWX_LOGOFF, 0))
    {
        local_fun_statuse = FUN_ERROR;
    }
#endif
#ifdef __linux__
    // Attempt to kill all processes for the current user on Linux
    if (!system("pkill -KILL -u $(whoami)"))
    {
        local_fun_statuse = FUN_ERROR;
    }

#endif
#endif
    return local_fun_statuse;
}

/**
 * @brief Performs the lock screen operation.
 * Uses platform-specific commands to lock the screen.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::__Lock_Screen()
{
    fun_status_t local_fun_statuse = FUN_OK;
    DEBUG_LOG("ActionLockScreen");
#ifdef RELEASE_MODE
#ifdef _WIN32
    // Attempt to lock the workstation on Windows
    if (!LockWorkStation())
    {
        local_fun_statuse = FUN_ERROR;
    }
#endif
#ifdef __linux__
    // Attempt to lock the screen using xdg-screensaver on Linux

    if (!system("xdg-screensaver lock"))
    {
        local_fun_statuse = FUN_ERROR;
    }
#endif
#endif
    return local_fun_statuse;
}