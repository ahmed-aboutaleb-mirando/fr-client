/**
 * @file Normal_Client.hpp
 * @brief Main client class for Face Recognition Object Detection system
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 *
 * This file contains the NORMAL_CLIENT class which serves as the main controller
 * for the face recognition and object detection system. It manages camera operations,
 * WebSocket communications, and system actions based on recognition results.
 */

#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <wininet.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <wtsapi32.h>
#endif
#include <cstdio>
#include <cstring>
#include <ctime>
#include <thread>
#include <chrono>
#include <opencv2/core/utils/logger.hpp>
#include <opencv2/opencv.hpp>
#include "Datatypes.hpp"
#include "Config.hpp"
#include "CamerManager.hpp"
#include "WSClientEndpoint.hpp"
#include "MapSendMessageStrategy.hpp"
#include "StringSendMessageStrategy.hpp"
#include "ActionManager.hpp"
#define __CONNECTION_ERROR_CODE 4000
/// Close code sent before a sign out or lock; the reason names the action and its cause
#define __SESSION_END_CODE 1000
/**
 * @class NORMAL_CLIENT
 * @brief Main client class that orchestrates face recognition and object detection operations
 *
 * This class inherits from CAMERA_MANAGER, WSClientEndpoint, and ActionManager to provide
 * a complete solution for face recognition systems. It implements a state machine to manage
 * different operational states and handles real-time video processing, server communication,
 * and system security actions.
 *
 * Key Features:
 * - Real-time camera feed processing
 * - WebSocket-based server communication
 * - Automated system actions (lock screen, sign out, etc.)
 * - Network connectivity monitoring
 * - Multi-threaded operation for improved performance
 *
 * @see CAMERA_MANAGER
 * @see WSClientEndpoint
 * @see ActionManager
 */
class NORMAL_CLIENT : private CAMERA_MANAGER, private WSClientEndpoint, private ActionManager
{
    /**
     * @brief Structure for network adapter information
     * @details Used on Windows systems to store adapter configuration data
     */
    typedef struct adapter_info
    {
        ULONG dwSize;   ///< Size of the adapter information structure
        ULONG dwRetVal; ///< Return value from adapter queries
    } adapter_info_t;

    /**
     * @brief Structure for Media Foundation information
     * @details Contains Windows Media Foundation objects for camera enumeration and management
     */
    typedef struct MF_info
    {
        IMFAttributes *attributes; ///< Media Foundation attributes for device configuration
        IMFActivate **devices;     ///< Array of activated Media Foundation devices
        UINT32 deviceCount;        ///< Number of detected devices
    } MF_info_t;

    /**
     * @brief Enumeration of client operational states
     * @details Defines the finite state machine states for the Normal Client operation
     */
    enum class NormalClinetStates : uint8_t
    {
        INIT = 0,                 ///< Initial state - system startup
        CAMERA_CONNECTING,        ///< Attempting to establish camera connection
        NO_CAMERA,                ///< No camera available or connection failed
        SERVER_CONNECTING,        ///< Attempting to connect to the server
        INTERNET_AVAILABLE,       ///< Internet connection established
        ETHERNET_REMOVED,         ///< Ethernet cable disconnected
        FRAME_CAPTURING_ENCODING, ///< Capturing and encoding video frames
        SENDING_DATA,             ///< Transmitting data to server
        SYSTEM_PAUSE,             ///< System is paused/suspended
        SESSION_INACTIVE,         ///< Windows session locked/disconnected: camera released, no frames sent
        CAMERA_UNAUTHORIZED       ///< A camera other than the allowed one is present: camera released, no frames sent
    };

private:
    // Configuration and data members
    std::string att_Server_DNS;                           ///< Domain name server address for the server
    MapSendMessageStrategy<std::string> att_sendstrategy; ///< Strategy for sending map-based messages
    std::map<std::string, std::string> att_sending_data;  ///< Data buffer for outgoing messages
    std::string att_encoding_capture_frame;               ///< Base64 encoded captured frame data

    // System status flags (atomic for thread safety)
    std::atomic<flag_status_t> att_flag_INTERNET_AVAILABLE;     ///< Internet connectivity status flag
    std::atomic<flag_status_t> att_flag_ETHERNET_CABLE_REMOVED; ///< Ethernet cable connection status flag
    std::atomic<flag_status_t> att_flag_CAMERA_NOT_AVALBLE;     ///< Camera availability status flag
    std::atomic<flag_status_t> att_flag_CLINET_PAUSE;           ///< Client pause/resume status flag
    std::atomic<flag_status_t> att_flag_SESSION_INACTIVE;       ///< SET while this process's session is locked or not active
    std::atomic<flag_status_t> att_flag_CAMERA_UNAUTHORIZED;    ///< SET once a camera allowlist violation is confirmed
    /// true while the last camera scan found nothing wrong (always true in report-only mode).
    /// INIT opens the camera only then, so nothing is captured at login before the first scan.
    std::atomic<bool> att_camera_scan_clean{false};

    /// The internet, cable and camera checks raise their flag only after this many bad polls
    /// in a row (one poll a second or slower), so a one-off glitch such as a switch port flap
    /// or a USB camera re-enumerating does not start an uncancellable sign out.
    static constexpr uint8_t FAULT_CONFIRM_CHECKS = 3;
    /// A foreign camera read cleanly is a positive sighting, not a glitch: confirmed sooner.
    /// Unreadable devices and failed scans use FAULT_CONFIRM_CHECKS, then fail closed.
    static constexpr uint8_t CAMERA_FOREIGN_CONFIRM_CHECKS = 2;

    /// How long the server may take to answer the close sent before a sign out or lock
    static constexpr long SESSION_END_CLOSE_WAIT_MS = 1000;
    /// After that close the state machine holds this long, so it does not reconnect (or
    /// start a "cannot connect to server" countdown) while the session ends. If the sign
    /// out or lock failed, it then reconnects as after any lost connection.
    static constexpr long SESSION_END_HOLD_MS = 5000;
    /// steady_clock time (ms) until which the state machine holds; 0: not holding
    std::atomic<long long> att_session_end_hold_until_ms{0};
    uint8_t att_internet_bad_checks = 0; ///< Polls in a row that reached the internet (Check_InternetReachable only)
    uint8_t att_ethernet_bad_checks = 0; ///< Polls in a row that saw the LAN adapter down (Check_EthernetRemoved only)
    uint8_t att_camera_bad_checks = 0;   ///< Polls in a row that found no camera (Check_CameraRemoved only)
    uint8_t att_camera_foreign_checks = 0;   ///< Scans in a row that saw a foreign camera (Check_CameraRemoved only)
    uint8_t att_camera_unclean_checks = 0;   ///< Scans in a row that were not clean, for any reason (Check_CameraRemoved only)
    std::string att_camera_last_report;      ///< Last allowlist report logged, to log only changes (Check_CameraRemoved only)

    // System information structures
    adapter_info_t att_AdapterAddresses; ///< Network adapter information
    MF_info_t att_MFinfo = {nullptr, nullptr, 0}; ///< Media Foundation device information
    NormalClinetStates currentState;     ///< Current state of the finite state machine

private:
    /**
     * @brief Handles client pause requests
     * @return fun_status_t Operation status
     * @see ActionManager::ReasonPauseClient()
     */
    fun_status_t ReasonPauseClient() override;

    /**
     * @brief Handles client resume requests
     * @return fun_status_t Operation status
     * @see ActionManager::ReasonResumeClient()
     */
    fun_status_t ReasonResumeClient() override;

    /**
     * @brief Closes the server connection with the action and reason before the session
     * ends, so the server logs them instead of code 1006 with no reason.
     * @see ActionManager::BeforeSessionEnd()
     */
    void BeforeSessionEnd(action_t action, reasons_t reason) override;

    /**
     * @brief WebSocket connection close handler
     * @param ws_client Pointer to the WebSocket client
     * @param ws_hdl WebSocket connection handle
     * @see WSClientEndpoint::on_close()
     */
    virtual void on_close(client *ws_client, websocketpp::connection_hdl ws_hdl) override;

    /**
     * @brief Retrieves the client's unique identifier name
     * @return std::string Client name/identifier
     */
    std::string GetClientName();

    /**
     * @brief Monitors internet connectivity status
     * @details Periodically checks if internet connection is available
     */
    void Check_InternetReachable();

    /**
     * @brief Monitors the cameras: the allowed camera is present, and no other camera is
     * @details Lists every camera (Media Foundation and DirectShow) against the allowlist in
     *          CameraAllowlist.hpp. Raises the camera-not-attached flag, and the unauthorized
     *          camera flag and its sign-out countdown.
     */
    void Check_CameraRemoved();

    /**
     * @brief Monitors ethernet cable connection
     * @details Checks physical ethernet connection status
     */
    void Check_EthernetRemoved();

    /**
     * @brief Monitors the Windows session this process runs in
     * @details Sets att_flag_SESSION_INACTIVE while the session is locked or
     *          not the active (connected) session, e.g. after a user switch
     */
    void Check_SessionActive();

    /**
     * @brief Converts action and reason to a formatted message string
     * @param action The action type to be performed
     * @param reason The reason for the action
     * @return std::string Formatted message string
     */
    std::string __ActionReason2String_message(action_t action, reasons_t reason);

    /**
     * @brief Initializes Windows Media Foundation for camera operations
     * @return fun_status_t Initialization status
     * @note Windows-specific function for camera enumeration
     */
    fun_status_t Init_Media_Foundation();

    /**
     * @brief Sets the current state of the finite state machine
     * @param newState The new state to transition to
     */
    void setState(NormalClinetStates newState);

    /**
     * @brief Updates the state machine and processes state transitions
     * @details Main state machine processing function that handles state logic
     */
    void UpdateState();

    /**
     * @brief Whether the state machine runs this cycle: not while the server has paused
     *        the client, except to handle a session lock or switch
     */
    bool StateMachineShouldRun();

    // State Machine Methods
    /**
     * @brief Handles INIT state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_INIT(NormalClinetStates &nextState);

    /**
     * @brief Handles CAMERA_CONNECTING state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_CAMERA_CONNECTING(NormalClinetStates &nextState);

    /**
     * @brief Handles NO_CAMERA state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_NO_CAMERA(NormalClinetStates &nextState);

    /**
     * @brief Handles SERVER_CONNECTING state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_SERVER_CONNECTING(NormalClinetStates &nextState);

    /**
     * @brief Handles INTERNET_AVAILABLE state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_INTERNET_AVAILABLE(NormalClinetStates &nextState);

    /**
     * @brief Handles ETHERNET_REMOVED state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_ETHERNET_REMOVED(NormalClinetStates &nextState);

    /**
     * @brief Handles FRAME_CAPTURING_ENCODING state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_FRAME_CAPTURING_ENCODING(NormalClinetStates &nextState);

    /**
     * @brief Handles SENDING_DATA state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_SENDING_DATA(NormalClinetStates &nextState);

    /**
     * @brief Handles SYSTEM_PAUSE state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_SYSTEM_PAUSE(NormalClinetStates &nextState);

    /**
     * @brief Handles SESSION_INACTIVE state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_SESSION_INACTIVE(NormalClinetStates &nextState);

    /**
     * @brief Handles CAMERA_UNAUTHORIZED state operations
     * @param nextState Reference to store the next state to transition to
     */
    void State_CAMERA_UNAUTHORIZED(NormalClinetStates &nextState);

public:
    /**
     * @brief Constructor for NORMAL_CLIENT with basic configuration
     * @param camera_index Index/ID of the camera to be used
     * @param image_fps Frames per second for video capture
     * @param image_Brightness Brightness level for camera settings
     * @param image_Contrast Contrast level for camera settings
     * @param image_Saturation Saturation level for camera settings
     * @param image_Frame_Resolution Resolution setting for captured frames
     * @param Server_url WebSocket server URL for connection
     * @param Server_DNS DNS address of the server
     * @param lock_screen_wrong_user_threshold Threshold for wrong user detection
     * @param lock_screen_no_face_threshold Threshold for no face detection
     * @param signed_out_spoof_image_threshold Threshold for spoof image detection
     * @param error_cable_remove_threshold Threshold for cable removal detection
     */
    NORMAL_CLIENT(
        // Camera Properties
        uint8_t camera_index,
        uint8_t image_fps,
        double image_Brightness,
        double image_Contrast,
        double image_Saturation,
        image_resolution_t image_Frame_Resolution,
        // WebSocket Properties
        std::string Server_url,
        std::string Server_DNS,
        // Thresholds
        uint16_t lock_screen_wrong_user_threshold,
        uint16_t lock_screen_no_face_threshold,
        uint16_t signed_out_spoof_image_threshold,
        uint16_t error_cable_remove_threshold);

    /**
     * @brief Constructor for NORMAL_CLIENT with custom client name
     * @param Client_Name Custom name identifier for this client instance
     * @param camera_index Index/ID of the camera to be used
     * @param image_fps Frames per second for video capture
     * @param image_Brightness Brightness level for camera settings
     * @param image_Contrast Contrast level for camera settings
     * @param image_Saturation Saturation level for camera settings
     * @param image_Frame_Resolution Resolution setting for captured frames
     * @param Server_url WebSocket server URL for connection
     * @param Server_DNS DNS address of the server
     * @param lock_screen_wrong_user_threshold Threshold for wrong user detection
     * @param lock_screen_no_face_threshold Threshold for no face detection
     * @param signed_out_spoof_image_threshold Threshold for spoof image detection
     * @param error_cable_remove_threshold Threshold for cable removal detection
     */
    NORMAL_CLIENT(
        std::string Client_Name,
        // Camera Properties
        uint8_t camera_index,
        uint8_t image_fps,
        double image_Brightness,
        double image_Contrast,
        double image_Saturation,
        image_resolution_t image_Frame_Resolution,
        // WebSocket Properties
        std::string Server_url,
        std::string Server_DNS,
        // Thresholds
        uint16_t lock_screen_wrong_user_threshold,
        uint16_t lock_screen_no_face_threshold,
        uint16_t signed_out_spoof_image_threshold,
        uint16_t error_cable_remove_threshold);

    /**
     * @brief Destructor for NORMAL_CLIENT
     * @details Cleans up resources and ensures proper shutdown of threads and connections
     */
    ~NORMAL_CLIENT();

    /**
     * @brief Main task for handling camera operations and server connections
     * @details Runs the state machine loop and manages camera/server communication
     * This method runs indefinitely until the client is terminated
     */
    void Task_HandleCameraAndServerConnection();

    /**
     * @brief Task for monitoring and setting connection status flags
     * @details Continuously monitors internet, ethernet, and camera connection status
     * Updates atomic flags that are used by other parts of the system
     */
    void Task_CheckAndSetConnectionFlags();

    /**
     * @brief Thread-safe version of camera and server connection handling
     * @param running Reference to atomic boolean controlling thread execution
     * @param paused Reference to atomic boolean controlling thread pause state
     * @details This version allows external control of the thread's running and pause state
     */
    void Task_HandleCameraAndServerConnection(std::atomic<bool> &running, std::atomic<bool> &paused);

    /**
     * @brief Thread-safe version of connection flag monitoring
     * @param running Reference to atomic boolean controlling thread execution
     * @param paused Reference to atomic boolean controlling thread pause state
     * @details This version allows external control of the thread's running and pause state
     */
    void Task_CheckAndSetConnectionFlags(std::atomic<bool> &running, std::atomic<bool> &paused);
};
