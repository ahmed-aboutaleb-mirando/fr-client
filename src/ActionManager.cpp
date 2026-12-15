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

// C++14 needs these definitions: std::chrono::seconds(...) binds the constants to a reference
constexpr int ActionManager::LOCAL_FAULT_COUNTDOWN_SECONDS;
constexpr int ActionManager::INTERNET_COUNTDOWN_SECONDS;
constexpr int ActionManager::SIGN_OUT_GRACE_RESET_SECONDS;

/**
 * @brief Default constructor for ActionManager.
 * Initializes all threshold values to 0.
 */
ActionManager::ActionManager() : att_lock_screen_wrong_user_threshold(0), att_lock_screen_no_face_threshold(0), att_signed_out_spoof_image_threshold(0),att_error_cable_remove_threshold(0),
                                 att_lock_screen_wrong_user_accumulated(0), att_lock_screen_no_face_accumulated(0), att_signed_out_spoof_image_accumulated(0),att_error_cable_remove_accumulated(0)
{
    // Initialize thresholds to 0
}

ActionManager::~ActionManager()
{
    StopSessionEndThread();
    {
        std::lock_guard<std::mutex> lock(att_fault_mutex);
        att_fault_thread_stop = true;
    }
    att_fault_cv.notify_all();
    if (att_fault_thread.joinable())
        att_fault_thread.join();
    att_fault_popup.Close();
    att_no_face_popup.Close();
    att_wrong_user_popup.Close();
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
        // Threshold reached: dismiss the warning, then lock the screen
        att_wrong_user_popup.Close();
        att_wrong_user_popup_shown = false;
        if (__Lock_Screen(REASON_WRONG_USER) == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Keep the count at the threshold: after unlocking, another wrong-user frame
        // locks again at once. Only a non-wrong-user frame (ReasonEmpty) resets it.
    }
    else
    {
        // Otherwise, increment the attempt count
        att_lock_screen_wrong_user_accumulated++;
        // Past half of the threshold: warn the user (once per wrong-user streak)
        if (!att_wrong_user_popup_shown &&
            att_lock_screen_wrong_user_accumulated >= att_lock_screen_wrong_user_threshold / 2)
        {
            att_wrong_user_popup.Show();
            att_wrong_user_popup_shown = true;
        }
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
        // Threshold reached: dismiss the warning, then lock the screen
        att_no_face_popup.Close();
        att_no_face_popup_shown = false;
        if (__Lock_Screen(REASON_NO_FACE) == FUN_ERROR)
        {
            local_fun_statuse = FUN_ERROR;
        }
        // Keep the count at the threshold: after unlocking, another no-face frame
        // locks again at once. Only a frame with a face (ReasonEmpty) resets it.
    }
    else
    {
        // Otherwise, increment the attempt count
        att_lock_screen_no_face_accumulated++;
        // Past half of the threshold: warn the user (once per no-face streak)
        if (!att_no_face_popup_shown &&
            att_lock_screen_no_face_accumulated >= att_lock_screen_no_face_threshold / 2)
        {
            att_no_face_popup.Show();
            att_no_face_popup_shown = true;
        }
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
    if (__Signed_Out(REASON_PHONE_DETECTION) == FUN_ERROR)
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
        if (__Signed_Out(REASON_SPOOF_IMAGE) == FUN_ERROR)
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

    // User is back in front of the camera
    att_no_face_popup.Close();
    att_no_face_popup_shown = false;
    att_wrong_user_popup.Close();
    att_wrong_user_popup_shown = false;

    return local_fun_statuse;
}

void ActionManager::ResetDetectionCounters()
{
    std::lock_guard<std::mutex> lock(att_action_mutex);
    // The wrong-user and no-face streaks deliberately survive a screen lock/unlock:
    // after unlocking, the next matching frame keeps counting from where it stopped
    // and a frame with the right user present (ReasonEmpty / NO_ACTION) resets both.
    att_signed_out_spoof_image_accumulated = 0;
    att_error_cable_remove_accumulated = 0;

    att_no_face_popup.Close();
    att_no_face_popup_shown = false;
    att_wrong_user_popup.Close();
    att_wrong_user_popup_shown = false;
}

/* The five handlers below run when the SERVER sends these reasons, and act at once.
 * Faults this client finds itself go through StartFaultCountdown instead (state machine),
 * so a local check that disagrees with the server (ClearFault) cannot cancel the server. */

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
        // If threshold is reached, attempt to sign out
        if (__Signed_Out(REASON_CABLE_REMOVE) == FUN_ERROR)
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
    if (__Signed_Out(REASON_CAMERA_NOT_ATTACH) == FUN_ERROR)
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
    if (__Signed_Out(REASON_CONNECT_TO_INTERNET) == FUN_ERROR)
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
    if (__Lock_Screen(REASON_CANNOT_CONNECT_TO_SERVER) == FUN_ERROR)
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
    if (__Lock_Screen(REASON_CANNOT_START_CAMERA) == FUN_ERROR)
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
    if (__Lock_Screen(REASON_BLOCKED_CLIENT) == FUN_ERROR)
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
    if (__Signed_Out(REASON_CLIENT_NOT_AVAILABLE) == FUN_ERROR)
    {
        local_function_status = FUN_ERROR;
    }
    return local_function_status;
}
/*++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++*/
/*____________________________________________________________________________________________________________________________________________________________________*/

/*common Lock_Screen & Signed_Out*/

/**
 * @brief Signs the user out for this reason.
 * Runs on the session-end thread (SessionEndLoop), so the caller (often the WebSocket
 * thread) is not blocked while the server is told why the connection closes.
 * @return FUN_OK: the sign out is queued.
 */
fun_status_t ActionManager::__Signed_Out(reasons_t reason)
{
    RequestSessionEnd(ACTION_SIGN_OUT, reason);
    return FUN_OK;
}

/**
 * @brief Locks the screen for this reason (see __Signed_Out).
 * @return FUN_OK: the lock is queued.
 */
fun_status_t ActionManager::__Lock_Screen(reasons_t reason)
{
    RequestSessionEnd(ACTION_LOCK_SCREEN, reason);
    return FUN_OK;
}

void ActionManager::RequestSessionEnd(action_t action, reasons_t reason)
{
    std::lock_guard<std::mutex> lock(att_session_end_mutex);
    if (att_session_end_stop)
        return;
    // A sign out waiting to run is not replaced by a lock
    if (att_session_end_pending && att_session_end_action == ACTION_SIGN_OUT && action != ACTION_SIGN_OUT)
        return;
    att_session_end_pending = true;
    att_session_end_action = action;
    att_session_end_reason = reason;
    if (!att_session_end_thread.joinable())
        att_session_end_thread = std::thread(&ActionManager::SessionEndLoop, this);
    att_session_end_cv.notify_all();
}

void ActionManager::SessionEndLoop()
{
    std::unique_lock<std::mutex> lock(att_session_end_mutex);
    while (true)
    {
        att_session_end_cv.wait(lock, [this]
                                { return att_session_end_stop || att_session_end_pending; });
        if (att_session_end_stop)
            return;
        const action_t action = att_session_end_action;
        const reasons_t reason = att_session_end_reason;
        att_session_end_pending = false;
        lock.unlock();
        // Tell the server first: once the session ends this process may be killed at once
        BeforeSessionEnd(action, reason);
        const fun_status_t status = (action == ACTION_SIGN_OUT) ? SignOutNow() : LockScreenNow();
        if (status == FUN_ERROR)
        {
            DEBUG_LOG((action == ACTION_SIGN_OUT ? "Sign out failed" : "Lock screen failed"));
        }
        lock.lock();
    }
}

void ActionManager::StopSessionEndThread()
{
    {
        std::lock_guard<std::mutex> lock(att_session_end_mutex);
        att_session_end_stop = true;
    }
    att_session_end_cv.notify_all();
    if (att_session_end_thread.joinable())
        att_session_end_thread.join();
}

/**
 * @brief Performs the sign out operation.
 * Uses platform-specific commands to sign out the user.
 * @return Status of the function execution.
 */
fun_status_t ActionManager::SignOutNow()
{
    fun_status_t local_fun_statuse = FUN_OK;

    DEBUG_LOG("ActionSignedOut");
#ifdef RELEASE_MODE
#ifdef _WIN32
    // Attempt to log off the user on Windows.
    // EWX_FORCE: do not ask apps (WM_QUERYENDSESSION), so the user cannot
    // cancel the sign out from the "apps are preventing sign out" screen.
    if (!ExitWindowsEx(EWX_LOGOFF | EWX_FORCE, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED))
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
fun_status_t ActionManager::LockScreenNow()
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

/*++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++*/
/*____________________________________________________________________________________________________________________________________________________________________*/

/* Local-fault countdown */

namespace
{
struct LocalFault
{
    reasons_t reason;
    bool signs_out;   ///< true: sign out when the countdown expires, false: lock the screen
    bool cancellable; ///< false: fixing the fault during the countdown does not cancel the action
    const char *message;
};

/// Faults that get a countdown, in the order they are listed in the popup.
const LocalFault kLocalFaults[] = {
    // Sign-out faults cannot be cancelled: disconnecting the internet, or plugging the cable
    // or camera back in, during the countdown must not let the user escape the sign out.
    {REASON_CONNECT_TO_INTERNET, true, false, "هذا الجهاز متصل بالإنترنت."},
    {REASON_CABLE_REMOVE, true, false, "كابل الشبكة غير موصول."},
    {REASON_CANNOT_CONNECT_TO_SERVER, false, true, "تعذر الاتصال بالخادم."},
    // Unplugging the other camera during the countdown must not cancel the sign out either.
    // Listed before "camera not attached": with only a foreign camera both are active, and
    // the first one is the reason reported to the server.
    {REASON_UNAUTHORIZED_CAMERA, true, false, "تم توصيل كاميرا غير مصرح بها."},
    {REASON_CAMERA_NOT_ATTACH, true, false, "الكاميرا غير موصولة."},
    {REASON_CANNOT_START_CAMERA, false, true, "تعذر تشغيل الكاميرا."},
};

uint32_t FaultBit(reasons_t reason) { return 1u << (uint32_t)reason; }

bool AnyFaultSignsOut(uint32_t active)
{
    for (const LocalFault &f : kLocalFaults)
        if (f.signs_out && (active & FaultBit(f.reason)))
            return true;
    return false;
}

/// "N seconds" in Arabic: 1 and 2 have their own forms, 3-10 take the plural
std::string ArabicSeconds(long long n)
{
    if (n == 1)
        return "ثانية واحدة";
    if (n == 2)
        return "ثانيتين";
    if (n <= 10)
        return std::to_string(n) + " ثوانٍ";
    return std::to_string(n) + " ثانية";
}

bool IsCancellable(reasons_t reason)
{
    for (const LocalFault &f : kLocalFaults)
        if (f.reason == reason)
            return f.cancellable;
    return true;
}
} // namespace

std::chrono::steady_clock::duration ActionManager::SignOutGrace(std::chrono::steady_clock::time_point now) const
{
    // A full countdown again once no sign-out fault has cleared for a while
    if (now - att_signout_grace_saved_at >= std::chrono::seconds(SIGN_OUT_GRACE_RESET_SECONDS))
        return std::chrono::seconds(LOCAL_FAULT_COUNTDOWN_SECONDS);
    return att_signout_grace_left;
}

/**
 * @brief Starts the local-fault countdown, or adds this fault to the running one.
 * A lock fault joining a running countdown does not extend it. A sign-out fault
 * joining a lock countdown sets the deadline to its own grace (SignOutGrace).
 */
void ActionManager::StartFaultCountdown(reasons_t reason)
{
    std::lock_guard<std::mutex> lock(att_fault_mutex);
    if (att_active_faults & FaultBit(reason))
        return; // already counting down for this fault
    DEBUG_LOG("Local fault raised: " + std::to_string((int)reason));
    const auto now = std::chrono::steady_clock::now();
    const bool signs_out = AnyFaultSignsOut(FaultBit(reason));
    if (!att_fault_countdown_running)
    {
        const std::chrono::steady_clock::duration lock_countdown = std::chrono::seconds(LOCAL_FAULT_COUNTDOWN_SECONDS);
        att_fault_countdown_running = true;
        att_fault_deadline = now + (signs_out ? SignOutGrace(now) : lock_countdown);
        att_fault_popup_header.clear();
    }
    else if (signs_out && !AnyFaultSignsOut(att_active_faults))
    {
        // A lock countdown becomes a sign out: the sign out gets its own grace,
        // not whatever the lock countdown had left
        att_fault_deadline = now + SignOutGrace(now);
    }
    if (reason == REASON_CONNECT_TO_INTERNET)
    {
        // Internet access gets a short countdown, never a longer one than already running
        const auto internet_deadline = now + std::chrono::seconds(INTERNET_COUNTDOWN_SECONDS);
        if (internet_deadline < att_fault_deadline)
            att_fault_deadline = internet_deadline;
    }
    att_active_faults |= FaultBit(reason);
    if (!att_fault_thread.joinable())
        att_fault_thread = std::thread(&ActionManager::FaultCountdownLoop, this);
    att_fault_cv.notify_all();
}

/**
 * @brief Marks a local fault as resolved; cancels the countdown once none remain.
 * A sign-out fault keeps the time it had left (see SIGN_OUT_GRACE_RESET_SECONDS).
 */
void ActionManager::ClearFault(reasons_t reason)
{
    std::lock_guard<std::mutex> lock(att_fault_mutex);
    if (!(att_active_faults & FaultBit(reason)))
        return;
    // A fault that cannot be cancelled stays active until the countdown expires
    if (!IsCancellable(reason))
        return;
    DEBUG_LOG("Local fault cleared: " + std::to_string((int)reason));
    att_active_faults &= ~FaultBit(reason);
    if (att_fault_countdown_running && AnyFaultSignsOut(FaultBit(reason)))
    {
        // A sign-out fault raised again soon resumes from here instead of a fresh countdown
        const auto now = std::chrono::steady_clock::now();
        const auto left = att_fault_deadline - now; // not std::max: windows.h defines a max macro
        att_signout_grace_left = left > std::chrono::steady_clock::duration::zero() ? left : std::chrono::steady_clock::duration::zero();
        att_signout_grace_saved_at = now;
    }
    if (att_active_faults == 0 && att_fault_countdown_running)
    {
        DEBUG_LOG("All local faults cleared: countdown cancelled");
        att_fault_countdown_running = false;
        att_fault_popup.Close();
    }
    att_fault_cv.notify_all(); // refresh the popup's fault list
}

/**
 * @brief Countdown worker: refreshes the popup every second and takes the
 * action (sign out if any active fault signs out, otherwise lock) at zero.
 */
void ActionManager::FaultCountdownLoop()
{
    using clock = std::chrono::steady_clock;
    std::unique_lock<std::mutex> lock(att_fault_mutex);
    while (!att_fault_thread_stop)
    {
        if (!att_fault_countdown_running)
        {
            att_fault_cv.wait(lock);
            continue;
        }

        const bool signs_out = AnyFaultSignsOut(att_active_faults);
        // Milliseconds left; under 1 ms counts as expired, so the popup never shows "0 seconds"
        const long long left_ms = std::chrono::duration_cast<std::chrono::milliseconds>(att_fault_deadline - clock::now()).count();
        if (left_ms <= 0)
        {
            // The fault reported to the server: the first active one that takes this action
            reasons_t action_reason = REASON_EMPTY;
            for (const LocalFault &f : kLocalFaults)
                if (f.signs_out == signs_out && (att_active_faults & FaultBit(f.reason)))
                {
                    action_reason = f.reason;
                    break;
                }
            // Countdown expired: take the action. A fault that persists starts a new countdown.
            att_fault_countdown_running = false;
            att_active_faults = 0;
            att_fault_popup.Close();
            if (signs_out)
            {
                // Grace used up by a sign out: the next session starts with a full one
                att_signout_grace_left = std::chrono::seconds(LOCAL_FAULT_COUNTDOWN_SECONDS);
                att_signout_grace_saved_at = clock::time_point();
            }
            lock.unlock();
            DEBUG_LOG((signs_out ? "Local fault countdown expired: signing out" : "Local fault countdown expired: locking screen"));
            if (signs_out)
                __Signed_Out(action_reason);
            else
                __Lock_Screen(action_reason);
            lock.lock();
            continue;
        }

        // Whole seconds left, rounded up
        const long long seconds_left = (left_ms + 999) / 1000;

        std::string header;
        for (const LocalFault &f : kLocalFaults)
            if (att_active_faults & FaultBit(f.reason))
                header += std::string(f.message) + "\n";
        header += signs_out ? "\nسيتم تسجيل خروجك خلال " : "\nسيتم قفل الشاشة خلال ";
        const std::string text = header + ArabicSeconds(seconds_left) + ".";

        if (header != att_fault_popup_header)
        {
            // New countdown or the fault list changed: reopen so the box is sized for the text
            att_fault_popup.Close();
            att_fault_popup.SetText(text);
            att_fault_popup.Show();
            att_fault_popup_header = header;
        }
        else
        {
            att_fault_popup.SetText(text);
        }

        // Wake at the next whole-second boundary, or earlier when a fault is raised/cleared
        att_fault_cv.wait_until(lock, att_fault_deadline - std::chrono::seconds(seconds_left - 1));
    }
}
