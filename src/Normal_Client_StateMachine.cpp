/**
 * @file Normal_Client_StateMachine.cpp
 * @brief Implementation of the finite state machine for the Normal Client
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 *
 * This file contains the implementation of all state machine methods for the NORMAL_CLIENT class.
 * It defines the behavior and transitions for each state in the client's operational lifecycle,
 * including initialization, camera connection, server communication, and data processing states.
 * The state machine ensures proper sequencing of operations and handles various error conditions
 * and connection scenarios.
 */

#include "Normal_Client.hpp"
#include "Logger.hpp"
/**---------------------------------------------------------------------------------------- */
/**
 * @brief Retrieves the client name.
 * @return std::string The name of the client.
 */
void NORMAL_CLIENT::State_INIT(NormalClinetStates &nextState)
{
    // Initial state: Check camera availability and transition accordingly
    DEBUG_LOG("Current State: INIT");
    if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == SET)
    {
        // Camera not available - transition to NO_CAMERA state
        DEBUG_LOG("Transition to NO_CAMERA: CAMERA_NOT_AVAILABLE is SET.");
        nextState = NormalClinetStates::NO_CAMERA;
    }
    else if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == UNSET)
    {
        // Camera available - attempt to start it and transition to connecting state
        DEBUG_LOG("Transition to CAMERA_CONNECTING: Starting the camera.");
        const fun_status_t start_status = Start_Camera();
        // Cameras are attached but the policy accepts none: show the "camera not
        // allowed" warning countdown immediately, which ends in a forced sign out.
        if (start_status != FUN_OK && IsCameraRejectedByPolicy())
        {
            DEBUG_LOG("Camera is attached but not allowed by the policy.");
            SetCameraNotAllowed(true);
            StartFaultCountdown(REASON_CAMERA_NOT_ATTACH);
        }
        nextState = NormalClinetStates::CAMERA_CONNECTING;
    }
    else
    {
        // No state change if flag is in unexpected state
    }
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_CAMERA_CONNECTING(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: CAMERA_CONNECTING");
    if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == SET)
    {
        // Camera became unavailable during connection attempt
        DEBUG_LOG("Transition to NO_CAMERA: CAMERA_NOT_AVAILABLE is SET.");
        Stop_Camera();
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CAMERA_NOT_ATTACH));
        nextState = NormalClinetStates::NO_CAMERA;
    }
    else if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == SET)
    {
        // Internet connection needs to be established first
        DEBUG_LOG("Transition to INTERNET_AVAILABLE: Internet is available.");
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CONNECT_TO_INTERNET));
        nextState = NormalClinetStates::INTERNET_AVAILABLE;
    }
    else if (att_flag_ETHERNET_CABLE_REMOVED.load(std::memory_order_relaxed) == SET)
    {
        // Physical connection lost - handle ethernet disconnection
        DEBUG_LOG("Transition to ETHERNET_REMOVED: Ethernet cable is removed.");
        Stop_Camera();
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CABLE_REMOVE));
        nextState = NormalClinetStates::ETHERNET_REMOVED;
    }
    else if (Get_CameraStatuse() == CAMERA_CLOSE)
    {
        // Camera connection failed - start the countdown and return to init state
        DEBUG_LOG("Transition to INIT: Camera status is CLOSE.");
        if (IsCameraRejectedByPolicy())
        {
            // Attached cameras exist but none is accepted: warning countdown then sign out
            SetCameraNotAllowed(true);
            StartFaultCountdown(REASON_CAMERA_NOT_ATTACH);
        }
        else
        {
            SetCameraNotAllowed(false);
            StartFaultCountdown(REASON_CANNOT_START_CAMERA);
        }
        nextState = NormalClinetStates::INIT;
    }
    else if (Get_CameraStatuse() == CAMERA_OPEN)
    {
        // Camera connected successfully - proceed to server connection.
        // REASON_CANNOT_START_CAMERA is cleared only once a frame is captured: a camera
        // that opens but delivers no frames must still reach the lock.
        DEBUG_LOG("Transition to SERVER_CONNECTING: Camera status is OPEN, connecting to server.");
        Connect_Server();
        nextState = NormalClinetStates::SERVER_CONNECTING;
    }
    else
    {
        // No state change for other camera states
    }
    // return FUN_OK;
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_NO_CAMERA(NormalClinetStates &nextState)
{
    // Implementation for NO_CAMERA state
    DEBUG_LOG("Current State: NO_CAMERA");
    if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == SET)
    {
        // Camera still unavailable - stay in NO_CAMERA state and notify error
        DEBUG_LOG("Remaining in NO_CAMERA: CAMERA_NOT_AVAILABLE is still SET.");
        SetCameraNotAllowed(IsCameraRejectedByPolicy());
        StartFaultCountdown(REASON_CAMERA_NOT_ATTACH);
        nextState = NormalClinetStates::NO_CAMERA;
    }
    else if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == UNSET)
    {
        // Camera became available - attempt connection
        DEBUG_LOG("Transition to CAMERA_CONNECTING: CAMERA_NOT_AVAILABLE is UNSET, starting the camera.");
        nextState = NormalClinetStates::INIT;
    }
    else
    {
        // No state change if flag is in unexpected state
    }
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_SERVER_CONNECTING(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: SERVER_CONNECTING");
    if (att_flag_ETHERNET_CABLE_REMOVED.load(std::memory_order_relaxed) == SET)
    {
        // Physical connection lost - handle ethernet disconnection
        DEBUG_LOG("Transition to ETHERNET_REMOVED: Ethernet cable is removed.");
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CABLE_REMOVE));
        Stop_Camera();
        nextState = NormalClinetStates::ETHERNET_REMOVED;
    }
    else if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == SET)
    {
        // Stay here while the internet is reachable, but make sure its countdown runs:
        // internet found while a connection attempt is still pending would otherwise never
        // start it, and a countdown whose sign out failed starts again.
        // StartFaultCountdown does nothing while this fault is already counting down.
        StartFaultCountdown(REASON_CONNECT_TO_INTERNET);
    }
    else if (Get_ConnectionStatuse() == CONNECTION_FAIL || Get_ConnectionStatuse() == CONNECTION_CLOSE)
    {
        // Connection attempt failed - retry camera connection
        DEBUG_LOG("Transition to CAMERA_CONNECTING: Connection status is FAIL/CLOSE.");
        StartFaultCountdown(REASON_CANNOT_CONNECT_TO_SERVER);
        nextState = NormalClinetStates::CAMERA_CONNECTING;
    }
    else if (Get_ConnectionStatuse() == CONNECTION_OPEN)
    {
        // Server connection successful - proceed to frame capture
        DEBUG_LOG("Transition to FRAME_CAPTURING_ENCODING: Connection status is OPEN.");
        ClearFault(REASON_CANNOT_CONNECT_TO_SERVER);
        nextState = NormalClinetStates::FRAME_CAPTURING_ENCODING;
    }
    else
    {
        // No state change for other connection states
    }
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_INTERNET_AVAILABLE(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: INTERNET_AVAILABLE");
    if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == SET)
    {
        // Internet still not ready - stay in current state
        DEBUG_LOG("Remaining in INTERNET_AVAILABLE: Internet is still available.");
        StartFaultCountdown(REASON_CONNECT_TO_INTERNET);
        nextState = NormalClinetStates::INTERNET_AVAILABLE;
        nextState = NormalClinetStates::SERVER_CONNECTING;
    }
    else if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == UNSET)
    {
        // Internet became available - attempt server connection
        DEBUG_LOG("Transition to SERVER_CONNECTING: Internet is unavailable.");
        nextState = NormalClinetStates::SERVER_CONNECTING;
    }
    else
    {
        // No state change if flag is in unexpected state
    }
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_ETHERNET_REMOVED(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: ETHERNET_REMOVED");
    if (att_flag_ETHERNET_CABLE_REMOVED.load(std::memory_order_relaxed) == SET)
    {
        // Cable still disconnected - stay in current state
        DEBUG_LOG("Remaining in ETHERNET_REMOVED: Ethernet cable is still removed.");
        StartFaultCountdown(REASON_CABLE_REMOVE);
        nextState = NormalClinetStates::ETHERNET_REMOVED;
    }
    else if (att_flag_ETHERNET_CABLE_REMOVED.load(std::memory_order_relaxed) == UNSET)
    {
        // Cable reconnected - attempt server connection
        DEBUG_LOG("Transition to INIT: Ethernet cable is reconnected.");
        nextState = NormalClinetStates::INIT;
    }
    else
    {
        // No state change if flag is in unexpected state
    }
    // return FUN_OK;
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_FRAME_CAPTURING_ENCODING(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: FRAME_CAPTURING_ENCODING");
    if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == SET)
    {
        // Internet connection needs to be established first
        DEBUG_LOG("Transition to INTERNET_AVAILABLE: Internet is available.");
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CONNECT_TO_INTERNET)); //
        nextState = NormalClinetStates::INTERNET_AVAILABLE;
    }
    else if (att_flag_CAMERA_NOT_AVALBLE.load(std::memory_order_relaxed) == SET)
    {
        // Camera disconnected during capture - stop camera and attempt reconnection
        DEBUG_LOG("Transition to NO_CAMERA: Camera status is CLOSE.");
        Stop_Camera();
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CAMERA_NOT_ATTACH));
        SetCameraNotAllowed(IsCameraRejectedByPolicy());
        StartFaultCountdown(REASON_CAMERA_NOT_ATTACH);
        nextState = NormalClinetStates::NO_CAMERA;
    }
    else if (Get_ConnectionStatuse() == CONNECTION_FAIL || Get_ConnectionStatuse() == CONNECTION_CLOSE)
    {
        // Server connection lost during capture - attempt reconnection
        DEBUG_LOG("Transition to CAMERA_CONNECTING: Connection status is FAIL/CLOSE.");
        StartFaultCountdown(REASON_CANNOT_CONNECT_TO_SERVER);
        nextState = NormalClinetStates::CAMERA_CONNECTING;
    }
    else if (Get_ConnectionStatuse() == CONNECTION_OPEN)
    {
        // All systems operational - capture and encode frame
        DEBUG_LOG("Capturing image and encoding data.");
        if (Capture_image() != FUN_OK)
        {
            // Camera stopped delivering frames: start the countdown and reopen it through
            // INIT, which also sends an unplugged camera to NO_CAMERA. Reopening in place
            // every cycle walked Start_Camera through every camera index.
            DEBUG_LOG("Capture failed: reopening the camera.");
            if (IsCameraRejectedByPolicy())
            {
                SetCameraNotAllowed(true);
                StartFaultCountdown(REASON_CAMERA_NOT_ATTACH);
            }
            else
            {
                SetCameraNotAllowed(false);
                StartFaultCountdown(REASON_CANNOT_START_CAMERA);
            }
            Stop_Camera();
            nextState = NormalClinetStates::INIT;
        }
        else
        {
            ClearFault(REASON_CANNOT_START_CAMERA);
            Get_ImageBase64Encoding(att_encoding_capture_frame);
            att_sending_data["image"] = att_encoding_capture_frame;
            nextState = NormalClinetStates::SENDING_DATA;
        }
    }
    else
    {
        // No state change for other connection states
    }
    // return FUN_OK;
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_SENDING_DATA(NormalClinetStates &nextState)
{
    DEBUG_LOG("Current State: SENDING_DATA");
    if (att_flag_ETHERNET_CABLE_REMOVED.load(std::memory_order_relaxed) == SET)
    {
        // Physical connection lost - handle ethernet disconnection
        DEBUG_LOG("Transition to ETHERNET_REMOVED: Ethernet cable is removed.");
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CABLE_REMOVE));
        Stop_Camera();
        nextState = NormalClinetStates::ETHERNET_REMOVED;
    }
    else if (att_flag_INTERNET_AVAILABLE.load(std::memory_order_relaxed) == SET)
    {
        // Internet connection needs attention
        DEBUG_LOG("Transition to INTERNET_AVAILABLE: Internet is available.");
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_CONNECT_TO_INTERNET)); //
        nextState = NormalClinetStates::INTERNET_AVAILABLE;
    }
    else
    {
        // Send captured frame data and return to capture state
        DEBUG_LOG("Sending data and transitioning to FRAME_CAPTURING_ENCODING.");
        send_message(att_sending_data);
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        nextState = NormalClinetStates::FRAME_CAPTURING_ENCODING;
    }
    // return FUN_OK;
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_SYSTEM_PAUSE(NormalClinetStates &nextState)
{
    // // Implementation for SYSTEM_PAUSE state
    // return FUN_OK;
}
/**----------------------------------------------------------------------------------------*/
void NORMAL_CLIENT::State_SESSION_INACTIVE(NormalClinetStates &nextState)
{
    // Camera is released and the server disconnected (done in UpdateState on entry).
    // Nothing is captured or sent until this session is unlocked / active again.
    if (att_flag_SESSION_INACTIVE.load(std::memory_order_relaxed) == SET)
    {
        nextState = NormalClinetStates::SESSION_INACTIVE;
    }
    else
    {
        // Session active again - restart from INIT (camera, then server connection).
        // Start clean: drop face streaks and a pause that a late message from the old
        // connection may have set; the new connection's server can pause again.
        DEBUG_LOG("Transition to INIT: session is active again.");
        ResetDetectionCounters();
        att_flag_CLINET_PAUSE.store(UNSET, std::memory_order_relaxed);
        nextState = NormalClinetStates::INIT;
    }
}
/**----------------------------------------------------------------------------------------*/