/**
 * @file Normal_Client.cpp
 * @brief Implementation of the NORMAL_CLIENT class main functionality
 * @author Mirando Team
 * @version 1.0
 * @date 2025
 *
 * This file contains the core implementation of the NORMAL_CLIENT class methods
 * including constructors, destructors, and the main task functions that handle
 * camera operations, server connections, and system monitoring. It provides
 * the central coordination logic for the face recognition system.
 */

#include "Normal_Client.hpp"
#include "CameraAllowlist.hpp"
#include "Logger.hpp"
#ifdef _WIN32
#include <lmcons.h> // UNLEN
#endif

// C++14: std::chrono::milliseconds(...) binds these to a reference, so they need a definition
constexpr long NORMAL_CLIENT::SESSION_END_CLOSE_WAIT_MS;
constexpr long NORMAL_CLIENT::SESSION_END_HOLD_MS;

namespace
{
/// Counts one more bad poll of a connection check. True once `needed` bad polls came in a
/// row; the caller resets the count on a good poll.
bool BadCheckConfirmed(uint8_t &bad_checks, uint8_t needed)
{
    if (bad_checks < needed)
        bad_checks++;
    return bad_checks >= needed;
}
} // namespace

/**
 * @brief Handles the closing of the WebSocket connection.
 *
 * @param ws_client Pointer to the WebSocket client.
 * @param ws_hdl WebSocket connection handle.
 */
void NORMAL_CLIENT::on_close(client *ws_client, websocketpp::connection_hdl ws_hdl)
{
    // A replaced connection closing late must not resume a client the current server paused
    if (!IsCurrentConnection(ws_hdl))
        return;
    // Call the base class on_close method
    WSClientEndpoint::on_close(ws_client, ws_hdl);

    // Check if the client pause flag is set
    if (att_flag_CLINET_PAUSE.load(std::memory_order_relaxed) == SET)
    {
        // Unset the client pause flag
        att_flag_CLINET_PAUSE.store(UNSET, std::memory_order_relaxed);
    }
}

/**
 * @brief Handles the reason for pausing the client.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t NORMAL_CLIENT::ReasonPauseClient()
{
    fun_status_t local_function_status = FUN_OK;
    DEBUG_LOG("Client Pause");
    // Set the client pause flag
    att_flag_CLINET_PAUSE = SET;
    return local_function_status;
}

/**
 * @brief Handles the reason for resuming the client.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t NORMAL_CLIENT::ReasonResumeClient()
{
    DEBUG_LOG("Client Resume");
    fun_status_t local_fun_statuse = FUN_OK;
    // Unset the client pause flag
    att_flag_CLINET_PAUSE = UNSET;
    return local_fun_statuse;
}

/**
 * @brief Closes the server connection with this action and reason, and waits for the
 * server's answer, before the user is signed out or the screen locked. A forced sign out
 * kills this process at once: without this the server sees only code 1006, no reason.
 */
void NORMAL_CLIENT::BeforeSessionEnd(action_t action, reasons_t reason)
{
    const long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    att_session_end_hold_until_ms.store(now_ms + SESSION_END_HOLD_MS, std::memory_order_relaxed);
    const bool answered = Disconnect_Server_And_Wait(__SESSION_END_CODE, __ActionReason2String_message(action, reason),
                                                     std::chrono::milliseconds(SESSION_END_CLOSE_WAIT_MS));
    DEBUG_LOG(std::string("Closed the server connection before the session ends: ") +
              (answered ? "server answered" : "no answer (or no open connection)"));
}

/**
 * @brief Retrieves the client name.
 *
 * @return std::string The client name.
 */
std::string NORMAL_CLIENT::GetClientName()
{
#ifdef _WIN32
    // Wide API, then UTF-8: GetUserNameA gives the system code page (e.g. CP-1256 for an
    // Arabic name), which is invalid UTF-8 and makes the frame's JSON serialization throw.
    wchar_t username[UNLEN + 1];
    DWORD username_len = UNLEN + 1;
    if (GetUserNameW(username, &username_len))
    {
        // -1: convert up to and including the terminating null
        int utf8_len = WideCharToMultiByte(CP_UTF8, 0, username, -1, nullptr, 0, nullptr, nullptr);
        if (utf8_len > 1)
        {
            std::string utf8_name(utf8_len, '\0');
            WideCharToMultiByte(CP_UTF8, 0, username, -1, &utf8_name[0], utf8_len, nullptr, nullptr);
            utf8_name.resize(utf8_len - 1); // drop the terminating null
            return utf8_name;
        }
    }
    return "unknown_user";
#else
    const char *username = getenv("USER");
    // Get the username on Unix-based systems
    if (username)
    {
        return std::string(username);
    }

    // Fallback to retrieving username from passwd struct
    struct passwd *pw = getpwuid(getuid());
    if (pw && pw->pw_name)
    {
        return std::string(pw->pw_name);
    }
    else
    {
        return "unknown_user";
    }
#endif
}

/**
 * @brief Checks if the internet is reachable.
 */
void NORMAL_CLIENT::Check_InternetReachable()
{
    // Check internet connection by attempting to connect to Google
    if (InternetCheckConnection("https://www.google.com", FLAG_ICC_FORCE_CONNECTION, 0) || InternetCheckConnection("https://www.youtube.com", FLAG_ICC_FORCE_CONNECTION, 0) || InternetCheckConnection("https://www.ultralytics.com", FLAG_ICC_FORCE_CONNECTION, 0))
    {
        // Set the internet available flag once FAULT_CONFIRM_CHECKS polls in a row reached it
        if (BadCheckConfirmed(att_internet_bad_checks, FAULT_CONFIRM_CHECKS))
        {
            att_flag_INTERNET_AVAILABLE.store(SET, std::memory_order_relaxed);
            DEBUG_LOG("******************Check Internet Reachable*********************");
            DEBUG_LOG("Internet is available!");
            DEBUG_LOG("**************************************************");
        }
    }
    else
    {
        // Unset the internet available flag
        att_internet_bad_checks = 0;
        att_flag_INTERNET_AVAILABLE.store(UNSET, std::memory_order_relaxed);
        ClearFault(REASON_CONNECT_TO_INTERNET);
    }
}

/**
 * @brief Checks the cameras against the allowlist (CameraAllowlist.hpp).
 *
 * Camera not attached: the allowed camera is missing (report-only mode: no camera at all,
 * as before), confirmed over FAULT_CONFIRM_CHECKS scans; the state machine starts its
 * countdown.
 *
 * Unauthorized camera: any other camera, including virtual cameras, or the allowed camera
 * twice. A foreign camera read cleanly is confirmed after CAMERA_FOREIGN_CONFIRM_CHECKS
 * scans; a scan that failed or could not read a device is never trusted and, after
 * FAULT_CONFIRM_CHECKS such scans, counts as a violation too (fail closed). The sign-out
 * countdown is raised here, so a pause from the server cannot hold it back.
 */
void NORMAL_CLIENT::Check_CameraRemoved()
{
    namespace allowlist = camera_allowlist;
    const allowlist::Rule rule = allowlist::ConfiguredRule();
    const allowlist::ScanResult scan = allowlist::Scan();
    const allowlist::Evaluation evaluation = allowlist::Evaluate(scan.entries, rule);

    // ---- Camera not attached ----
    // A failed listing changes nothing here; it is an unclean scan below.
    const bool listing_ok = CAMERA_ALLOWLIST_ENFORCE ? scan.Ok() : scan.mf_ok;
    if (listing_ok)
    {
        const bool missing = CAMERA_ALLOWLIST_ENFORCE ? evaluation.allowed_devices == 0 : scan.mf_count == 0;
        if (missing)
        {
            // Set the camera not available flag once FAULT_CONFIRM_CHECKS polls in a row found no camera
            if (BadCheckConfirmed(att_camera_bad_checks, FAULT_CONFIRM_CHECKS))
            {
                DEBUG_LOG("******************Check Camera Removed*********************");
                DEBUG_LOG("Camera is not available");
                DEBUG_LOG("**************************************************");
                att_flag_CAMERA_NOT_AVALBLE.store(SET, std::memory_order_relaxed);
            }
        }
        else
        {
            // Unset the camera not available flag
            att_camera_bad_checks = 0;
            att_flag_CAMERA_NOT_AVALBLE.store(UNSET, std::memory_order_relaxed);
            ClearFault(REASON_CAMERA_NOT_ATTACH);
        }
    }

    // ---- Camera allowlist ----
    const bool foreign = evaluation.Violation();
    const bool clean = scan.Ok() && !foreign && evaluation.unreadable == 0;
    bool confirmed = false;
    if (clean)
    {
        att_camera_foreign_checks = 0;
        att_camera_unclean_checks = 0;
    }
    else
    {
        const bool unclean_confirmed = BadCheckConfirmed(att_camera_unclean_checks, FAULT_CONFIRM_CHECKS);
        bool foreign_confirmed = false;
        if (foreign)
            foreign_confirmed = BadCheckConfirmed(att_camera_foreign_checks, CAMERA_FOREIGN_CONFIRM_CHECKS);
        else
            att_camera_foreign_checks = 0;
        confirmed = foreign_confirmed || unclean_confirmed;
    }

    // Log what was found, only when it changes
    std::string report;
    if (!clean)
    {
        report = "Camera allowlist violation:";
        if (!scan.mf_ok)
            report += " [Media Foundation listing failed]";
        if (!scan.dshow_ok)
            report += " [DirectShow listing failed]";
        if (evaluation.allowed_devices > 1)
            report += " [allowed camera present " + std::to_string(evaluation.allowed_devices) + " times]";
        if (evaluation.unreadable > 0)
            report += " [" + std::to_string(evaluation.unreadable) + " device(s) could not be read]";
        for (const allowlist::Entry &entry : evaluation.foreign)
            report += "\n  foreign: " + allowlist::Describe(entry);
        if (confirmed)
            report += CAMERA_ALLOWLIST_ENFORCE ? "\n  confirmed: signing out" : "\n  confirmed: report-only, no action";
    }
    if (report != att_camera_last_report)
    {
        DEBUG_LOG((report.empty() ? std::string("Camera allowlist: only the allowed camera is present") : report));
        att_camera_last_report = report;
    }

    // Report-only: never block INIT, never act
    att_camera_scan_clean.store(clean || !CAMERA_ALLOWLIST_ENFORCE, std::memory_order_relaxed);
    if (!CAMERA_ALLOWLIST_ENFORCE)
        return;

    if (confirmed)
    {
        // The state machine releases the camera and stops sending (CAMERA_UNAUTHORIZED)
        att_flag_CAMERA_UNAUTHORIZED.store(SET, std::memory_order_relaxed);
        // Not while this session is locked or switched away: its user is not at it (another
        // session may have plugged the camera in). It starts as soon as the session is back.
        // StartFaultCountdown does nothing while this fault is already counting down.
        if (att_flag_SESSION_INACTIVE.load(std::memory_order_relaxed) == UNSET)
            StartFaultCountdown(REASON_UNAUTHORIZED_CAMERA);
    }
    else if (clean)
    {
        att_flag_CAMERA_UNAUTHORIZED.store(UNSET, std::memory_order_relaxed);
        // The fault is not cancellable: this never stops a countdown that has started
        ClearFault(REASON_UNAUTHORIZED_CAMERA);
    }
}

/**
 * @brief Checks if the ethernet cable is removed.
 */
void NORMAL_CLIENT::Check_EthernetRemoved()
{
    if (!ETHERNET_CHECK_ENABLE)
    {
        // Check turned off in Config.hpp: never report a removed cable
        att_ethernet_bad_checks = 0;
        att_flag_ETHERNET_CABLE_REMOVED.store(UNSET, std::memory_order_relaxed);
        return;
    }

    char ipv4_buffer[INET6_ADDRSTRLEN] = {0};
    sockaddr_in *ipv4 = nullptr;
    ULONG dwSize = 0;
    ULONG dwRetVal = 0;
    // First call to get the necessary buffer size (same flags as the real call below)
    dwRetVal = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, nullptr, &dwSize);
    if (dwRetVal != ERROR_BUFFER_OVERFLOW)
    {
        DEBUG_LOG("GetAdaptersAddresses failed with error: " + std::to_string(dwRetVal));
        return;
    }
    // Allocate buffer for adapter information; unique_ptr frees it on every return path.
    // Do NOT call release() on it: that drops ownership without freeing and leaks the buffer.
    auto pAdapterAddresses = std::unique_ptr<IP_ADAPTER_ADDRESSES, decltype(&::free)>{
        (IP_ADAPTER_ADDRESSES *)malloc(dwSize), ::free};
    if (!pAdapterAddresses)
    {
        DEBUG_LOG("Memory allocation failed for IP_ADAPTER_ADDRESSES");
        return;
    }
    // Get the adapter information
    dwRetVal = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, pAdapterAddresses.get(), &dwSize);
    if (dwRetVal == NO_ERROR)
    {
        IP_ADAPTER_ADDRESSES *pAdapter = pAdapterAddresses.get();
        while (pAdapter)
        {
            IP_ADAPTER_DNS_SERVER_ADDRESS *pDnsServer = pAdapter->FirstDnsServerAddress;
            if (pDnsServer != nullptr && pDnsServer->Address.lpSockaddr != nullptr)
            {
                sockaddr *sa = pDnsServer->Address.lpSockaddr;
                ipv4 = (sockaddr_in *)sa;
                inet_ntop(AF_INET, &ipv4->sin_addr, ipv4_buffer, INET6_ADDRSTRLEN);
                // Determine connection status
                if (std::string(ipv4_buffer).find(att_Server_DNS) != std::string::npos)
                {
                    if (pAdapter->OperStatus != IfOperStatusUp)
                    {
                        // Set the ethernet cable removed flag once FAULT_CONFIRM_CHECKS polls in a row saw it down
                        if (BadCheckConfirmed(att_ethernet_bad_checks, FAULT_CONFIRM_CHECKS))
                        {
                            DEBUG_LOG("******************Check Ethernet Removed*********************");
                            DEBUG_LOG("Adapter Name: " + std::string(pAdapterAddresses->AdapterName));

                            DEBUG_LOG("Type: " + std::to_string(pAdapterAddresses->IfType));
                            DEBUG_LOG("FirstDnsServerAddress: " + std::string(ipv4_buffer));
                            DEBUG_LOG("Status: " + std::to_string(pAdapterAddresses->OperStatus));
                            DEBUG_LOG("**************************************************");
                            att_flag_ETHERNET_CABLE_REMOVED.store(SET, std::memory_order_relaxed);
                        }
                    }
                    else
                    {
                        // Unset the ethernet cable removed flag
                        att_ethernet_bad_checks = 0;
                        att_flag_ETHERNET_CABLE_REMOVED.store(UNSET, std::memory_order_relaxed);
                        ClearFault(REASON_CABLE_REMOVE);
                    }
                    break;
                }
                // Move to the next adapter
            }
            pAdapter = pAdapter->Next;
        }
    }
    else
    {
        DEBUG_LOG("GetAdaptersAddresses failed with error: " + std::to_string(dwRetVal));
    }
}

/**
 * @brief Checks whether this process's Windows session is locked or inactive.
 *
 * Sets att_flag_SESSION_INACTIVE while the session is locked (Win+L, or locked by
 * the client) or not the active console/remote session (e.g. another user was
 * switched in). While it is set the state machine sends no frames and releases
 * the camera so the active session's client can use it.
 */
void NORMAL_CLIENT::Check_SessionActive()
{
#ifdef _WIN32
    LPWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, &buffer, &bytes) || buffer == nullptr)
    {
        DEBUG_LOG("WTSQuerySessionInformation failed with error: " + std::to_string(GetLastError()));
        return;
    }
    const WTSINFOEXW *info = reinterpret_cast<const WTSINFOEXW *>(buffer);
    bool inactive = false;
    if (info->Level == 1)
    {
        const WTSINFOEX_LEVEL1_W &level1 = info->Data.WTSInfoExLevel1;
        inactive = (level1.SessionFlags == WTS_SESSIONSTATE_LOCK) || (level1.SessionState != WTSActive);
    }
    WTSFreeMemory(buffer);

    const flag_status_t newValue = inactive ? SET : UNSET;
    if (att_flag_SESSION_INACTIVE.exchange(newValue, std::memory_order_relaxed) != newValue)
    {
        if (inactive)
        {
            DEBUG_LOG("Session locked/inactive: stop sending frames");
        }
        else
        {
            DEBUG_LOG("Session active again: resume");
        }
    }
#endif
}

/**
 * @brief Converts action and reason to a JSON string message.
 *
 * @param action The action taken.
 * @param reason The reason for the action.
 * @return std::string The JSON string message.
 */
std::string NORMAL_CLIENT::__ActionReason2String_message(action_t action, reasons_t reason)
{
    // Convert action and reason to JSON string
    return "{\"action\":" + std::to_string(action) + ",\"reason\":" + std::to_string(reason) + " }";
}

/**
 * @brief Initializes the Media Foundation.
 *
 * @return fun_status_t Status of the function execution.
 */
fun_status_t NORMAL_CLIENT::Init_Media_Foundation()
{
    fun_status_t local_function_status = FUN_OK;

    // Initialize Media Foundation
    HRESULT hr = MFStartup(MF_VERSION);
    if (FAILED(hr))
    {
        std::cerr << "Failed to initialize Media Foundation!" << std::endl;
        return FUN_ERROR;
    }
    // Create an attribute store for device enumeration
    hr = MFCreateAttributes(&att_MFinfo.attributes, 1);
    if (FAILED(hr))
    {
        std::cerr << "Failed to create Media Foundation attributes!" << std::endl;
        att_MFinfo.attributes = nullptr;
        MFShutdown();
        return FUN_ERROR;
    }

    // Specify that we want to enumerate video capture devices
    hr = att_MFinfo.attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    if (FAILED(hr))
    {
        std::cerr << "Failed to set device enumeration filter!" << std::endl;
        att_MFinfo.attributes->Release();
        att_MFinfo.attributes = nullptr;
        MFShutdown();
        local_function_status = FUN_ERROR;
    }

    return local_function_status;
}

/**
 * @brief Sets the state of the client.
 *
 * @param newState The new state to set.
 */
void NORMAL_CLIENT::setState(NormalClinetStates newState)
{
    // Print state transition message
    DEBUG_LOG("Transitioning from NormalClinetStates " + std::to_string(static_cast<int>(currentState)) + " to NormalClinetStates " + std::to_string(static_cast<int>(newState)));
    // Set the new state
    currentState = newState;
}

/**
 * @brief Constructor for NORMAL_CLIENT.
 *
 * @param camera_index Index of the camera.
 * @param image_fps Frames per second of the image.
 * @param image_Brightness Brightness of the image.
 * @param image_Contrast Contrast of the image.
 * @param image_Saturation Saturation of the image.
 * @param image_Frame_Resolution Resolution of the image frame.
 * @param Server_url URL of the server.
 * @param Server_DNS DNS of the server.
 * @param lock_screen_wrong_user_threshold Threshold for wrong user lock screen.
 * @param lock_screen_no_face_threshold Threshold for no face lock screen.
 * @param signed_out_spoof_image_threshold Threshold for signed out spoof image.
 */
NORMAL_CLIENT::NORMAL_CLIENT(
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
    uint16_t error_cable_remove_threshold) : CAMERA_MANAGER(camera_index, image_fps, image_Brightness, image_Contrast, image_Saturation, image_Frame_Resolution),
                                             WSClientEndpoint(Server_url), ActionManager(lock_screen_wrong_user_threshold, lock_screen_no_face_threshold, signed_out_spoof_image_threshold, error_cable_remove_threshold),
                                             currentState(NormalClinetStates::INIT), att_Server_DNS(Server_DNS)
{
    // Set the logging level to show only errors to avoid excessive log outputs.
    cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    // Assign the client name
    att_sending_data["user_name"].assign(GetClientName());
    // Initialize flags
    att_flag_INTERNET_AVAILABLE.store(UNSET, std::memory_order_relaxed);
    att_flag_ETHERNET_CABLE_REMOVED.store(UNSET, std::memory_order_relaxed);
    att_flag_CAMERA_NOT_AVALBLE.store(UNSET, std::memory_order_relaxed);
    att_flag_CLINET_PAUSE.store(UNSET, std::memory_order_relaxed);
    att_flag_SESSION_INACTIVE.store(UNSET, std::memory_order_relaxed);
    att_flag_CAMERA_UNAUTHORIZED.store(UNSET, std::memory_order_relaxed);
    // Set the message strategy and handler
    set_sendMessageStrategy(&att_sendstrategy);
    set_receiveMessageHandler([this](std::string msg)
                              { this->TakeDecisionAction(msg); });
    // Initialize Media Foundation
    if (Init_Media_Foundation() == FUN_OK)
    {
    }
}

/**
 * @brief Constructor for NORMAL_CLIENT with client name.
 *
 * @param Client_Name Name of the client.
 * @param camera_index Index of the camera.
 * @param image_fps Frames per second of the image.
 * @param image_Brightness Brightness of the image.
 * @param image_Contrast Contrast of the image.
 * @param image_Saturation Saturation of the image.
 * @param image_Frame_Resolution Resolution of the image frame.
 * @param Server_url URL of the server.
 * @param Server_DNS DNS of the server.
 * @param lock_screen_wrong_user_threshold Threshold for wrong user lock screen.
 * @param lock_screen_no_face_threshold Threshold for no face lock screen.
 * @param signed_out_spoof_image_threshold Threshold for signed out spoof image.
 */
NORMAL_CLIENT::NORMAL_CLIENT(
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
    uint16_t error_cable_remove_threshold) : CAMERA_MANAGER(camera_index, image_fps, image_Brightness, image_Contrast, image_Saturation, image_Frame_Resolution),
                                             WSClientEndpoint(Server_url), ActionManager(lock_screen_wrong_user_threshold, lock_screen_no_face_threshold, signed_out_spoof_image_threshold, error_cable_remove_threshold),
                                             currentState(NormalClinetStates::INIT), att_Server_DNS(Server_DNS)
{
    // Set the logging level to show only errors to avoid excessive log outputs.
    cv::utils::logging::setLogLevel(cv::utils::logging::LOG_LEVEL_ERROR);
    att_sending_data["user_name"].assign(Client_Name);
    att_flag_INTERNET_AVAILABLE.store(UNSET, std::memory_order_relaxed);
    att_flag_ETHERNET_CABLE_REMOVED.store(UNSET, std::memory_order_relaxed);
    att_flag_CAMERA_NOT_AVALBLE.store(UNSET, std::memory_order_relaxed);
    att_flag_CLINET_PAUSE.store(UNSET, std::memory_order_relaxed);
    att_flag_SESSION_INACTIVE.store(UNSET, std::memory_order_relaxed);
    att_flag_CAMERA_UNAUTHORIZED.store(UNSET, std::memory_order_relaxed);
    set_sendMessageStrategy(&att_sendstrategy);
    set_receiveMessageHandler([this](std::string msg)
                              { this->TakeDecisionAction(msg); });
    if (Init_Media_Foundation() == FUN_OK)
    {
    }
}

/**
 * @brief Destructor for NORMAL_CLIENT.
 */
NORMAL_CLIENT::~NORMAL_CLIENT()
{
    // BeforeSessionEnd uses this object: stop its thread before anything is destroyed
    StopSessionEndThread();
    Stop_Camera();
    Disconnect_Server();
    if (att_MFinfo.attributes != nullptr)
    {
        att_MFinfo.attributes->Release();
        att_MFinfo.attributes = nullptr;
    }
    MFShutdown();
}

/**
 * @brief Updates the state of the client based on various conditions and flags.
 * The state machine handles camera connectivity, server connection, and data transmission.
 */
void NORMAL_CLIENT::UpdateState()
{
    NormalClinetStates nextState = currentState; // Initialize next state to current state
    DEBUG_LOG("Current State: " + std::to_string(static_cast<int>(currentState)));
    // Session locked/switched away: checked before every state so no state can
    // capture, send, or reopen the camera while the user is not at this session.
    if (att_flag_SESSION_INACTIVE.load(std::memory_order_relaxed) == SET && currentState != NormalClinetStates::SESSION_INACTIVE)
    {
        DEBUG_LOG("Transition to SESSION_INACTIVE: session is locked or inactive.");
        Stop_Camera();
        // Already closed with its reason if the client locked the screen itself
        Disconnect_Server(1000, "Session locked or inactive");
        att_sending_data.erase("image");
        att_encoding_capture_frame.clear();
        // Wrong-user and no-face counts are kept so they continue after the unlock;
        // only spoof/cable streaks are cleared here.
        ResetDetectionCounters();
        // The server's pause belonged to the connection just closed
        att_flag_CLINET_PAUSE.store(UNSET, std::memory_order_relaxed);
        // The lock happened: an unlock reconnects at once, not after the session-end hold
        att_session_end_hold_until_ms.store(0, std::memory_order_relaxed);
        setState(NormalClinetStates::SESSION_INACTIVE);
        return;
    }
    // Signing out or locking: the connection was closed on purpose, do not reconnect
    const long long hold_until = att_session_end_hold_until_ms.load(std::memory_order_relaxed);
    if (hold_until != 0)
    {
        const long long now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (now_ms < hold_until)
            return;
        DEBUG_LOG("Session did not end: resuming the state machine");
        att_session_end_hold_until_ms.store(0, std::memory_order_relaxed);
    }
    // Camera allowlist violation: release the camera and stop sending before any state runs
    // (INIT would reopen it). Its sign-out countdown is raised by Check_CameraRemoved.
    // Not while the session is inactive: SESSION_INACTIVE owns that time (the camera is
    // already released), and leaving it here would bounce between the two states every
    // cycle. On unlock SESSION_INACTIVE goes to INIT, and this catches the violation then.
    if (att_flag_CAMERA_UNAUTHORIZED.load(std::memory_order_relaxed) == SET &&
        att_flag_SESSION_INACTIVE.load(std::memory_order_relaxed) == UNSET &&
        currentState != NormalClinetStates::CAMERA_UNAUTHORIZED)
    {
        DEBUG_LOG("Transition to CAMERA_UNAUTHORIZED: a camera other than the allowed one is present.");
        Stop_Camera();
        Disconnect_Server(__CONNECTION_ERROR_CODE, __ActionReason2String_message(ACTION_ERROR, REASON_UNAUTHORIZED_CAMERA));
        att_sending_data.erase("image");
        att_encoding_capture_frame.clear();
        setState(NormalClinetStates::CAMERA_UNAUTHORIZED);
        return;
    }
    // State machine implementation using switch-case
    switch (currentState)
    {
    case NormalClinetStates::INIT:
        // Handle initialization state
        State_INIT(nextState);
        break;
    case NormalClinetStates::NO_CAMERA:
        // Handle case when camera is not available
        State_NO_CAMERA(nextState);
        break;
    case NormalClinetStates::CAMERA_CONNECTING:
        // Handle camera connection process
        State_CAMERA_CONNECTING(nextState);
        break;
    case NormalClinetStates::SERVER_CONNECTING:
        // Handle server connection process
        State_SERVER_CONNECTING(nextState);
        break;
    case NormalClinetStates::INTERNET_AVAILABLE:
        // Handle internet availability state
        State_INTERNET_AVAILABLE(nextState);
        break;
    case NormalClinetStates::ETHERNET_REMOVED:
        // Handle physical network disconnection
        State_ETHERNET_REMOVED(nextState);
        break;
    case NormalClinetStates::FRAME_CAPTURING_ENCODING:
        // Handle frame capture and encoding process
        State_FRAME_CAPTURING_ENCODING(nextState);
        break;
    case NormalClinetStates::SENDING_DATA:
        // Handle data transmission to server
        State_SENDING_DATA(nextState);
        break;
    case NormalClinetStates::SESSION_INACTIVE:
        // Session locked/inactive: wait until it becomes active again
        State_SESSION_INACTIVE(nextState);
        break;
    case NormalClinetStates::CAMERA_UNAUTHORIZED:
        // Allowlist violation: wait until only the allowed camera is present
        State_CAMERA_UNAUTHORIZED(nextState);
        break;
    default:
        break;
    }
    setState(nextState); // Update the current state to the next state
}
/**
 * @brief Whether the state machine runs this cycle. A pause from the server stops it,
 * but a session lock or switch must still release the camera for the active session,
 * so it also runs while the session is inactive or the state is still SESSION_INACTIVE.
 */
bool NORMAL_CLIENT::StateMachineShouldRun()
{
    return att_flag_CLINET_PAUSE.load(std::memory_order_relaxed) == UNSET ||
           att_flag_SESSION_INACTIVE.load(std::memory_order_relaxed) == SET ||
           currentState == NormalClinetStates::SESSION_INACTIVE;
}

/**
 * @brief Handles the camera and server connection tasks.
 */
void NORMAL_CLIENT::Task_HandleCameraAndServerConnection()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    while (1)
    {
        if (StateMachineShouldRun())
        {
            try
            {
                UpdateState();
            }
            catch (const std::exception &e)
            {
                // An uncaught exception would end the process and stop all monitoring:
                // drop this cycle and run the same state again
                DEBUG_LOG(std::string("State machine cycle failed: ") + e.what());
            }
            // Several states loop without blocking; yield so the thread does not spin a full core.
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

/**
 * @brief Checks and sets the connection flags.
 */
void NORMAL_CLIENT::Task_CheckAndSetConnectionFlags()
{
    std::vector<std::thread> embeddedThreads;
    // Was `const uint8_t delay = 1000;`, which silently truncates to 232 ms.
    const std::chrono::milliseconds delay(1000);
    const auto Check_CameraRemoved_lambda = [&]()
    {
        while (1)
        {
            this->Check_CameraRemoved();
            std::this_thread::sleep_for(delay);
        }
    };

    const auto Check_EthernetRemoved_lambda = [&]()
    {
        while (1)
        {
            this->Check_EthernetRemoved();
            std::this_thread::sleep_for(delay);
        }
    };

    const auto Check_SessionActive_lambda = [&]()
    {
        while (1)
        {
            this->Check_SessionActive();
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    };

    const auto Check_InternetReachable_lambda = [&]()
    {
        while (1)
        {
            this->Check_InternetReachable();
            std::this_thread::sleep_for(delay);
        }
    };

    embeddedThreads.reserve(4);
    embeddedThreads.push_back(std::thread(Check_CameraRemoved_lambda));
    embeddedThreads.push_back(std::thread(Check_EthernetRemoved_lambda));
    embeddedThreads.push_back(std::thread(Check_InternetReachable_lambda));
    embeddedThreads.push_back(std::thread(Check_SessionActive_lambda));

    for (auto &thread : embeddedThreads)
    {
        if (thread.joinable())
        {
            thread.join();
        }
    }
}

/**
 * @brief Handles the camera and server connection tasks with control flags.
 *
 * @param running Atomic boolean indicating if the task is running.
 * @param paused Atomic boolean indicating if the task is paused.
 */
void NORMAL_CLIENT::Task_HandleCameraAndServerConnection(std::atomic<bool> &running, std::atomic<bool> &paused)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    while (running.load())
    {
        if (paused.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if (StateMachineShouldRun())
        {
            try
            {
                UpdateState();
            }
            catch (const std::exception &e)
            {
                DEBUG_LOG(std::string("State machine cycle failed: ") + e.what());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

/**
 * @brief Checks and sets the connection flags with control flags.
 *
 * @param running Atomic boolean indicating if the task is running.
 * @param paused Atomic boolean indicating if the task is paused.
 */
void NORMAL_CLIENT::Task_CheckAndSetConnectionFlags(std::atomic<bool> &running, std::atomic<bool> &paused)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    while (running.load())
    {
        if (paused.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        Check_CameraRemoved();
        Check_EthernetRemoved();
        Check_InternetReachable();
        Check_SessionActive();
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }
}