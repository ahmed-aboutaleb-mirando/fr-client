#ifndef ACTIONMANAGER_HPP
#define ACTIONMANAGER_HPP

/**
 * @file ActionManager.hpp
 * @brief Provides an interface for managing system actions, including locking the screen and handling signed out cases.
 */

#include "Datatypes.hpp"
#include <mutex>

/**
 * @class ActionManager
 * @brief Manages system actions, such as locking the screen and handling signed out cases.
 *
 * This class provides methods for taking decisions based on received action messages. It also allows configuration of lock screen thresholds.
 */
class ActionManager {
private:
    /**
     * Threshold values for different conditions that trigger specific actions.
     */
    uint16_t att_lock_screen_wrong_user_threshold; ///< Threshold for detecting wrong user attempts
    uint16_t att_lock_screen_no_face_threshold;   ///< Threshold for detecting no face detected
    uint16_t att_signed_out_spoof_image_threshold; ///< Threshold for spoof image detection
    uint16_t att_error_cable_remove_threshold; ///< Threshold for spoof image detection

    uint16_t att_lock_screen_wrong_user_accumulated; 
    uint16_t att_lock_screen_no_face_accumulated;
    uint16_t att_signed_out_spoof_image_accumulated;
    uint16_t att_error_cable_remove_accumulated;

    /// Serializes TakeDecisionAction: it is called from both the WebSocket (ASIO) thread
    /// and the state-machine thread, and updates the counters above.
    std::mutex att_action_mutex;


protected:
    /**
     * @brief Common lock screen and signed out actions.
     *
     * These methods provide common reasons for lock screen and signed out cases.
     */
    fun_status_t __Signed_Out(); ///< Signed out action
    fun_status_t __Lock_Screen(); ///< Lock screen action
    /**
     * @brief System actions.
     *
     * These methods are responsible for taking decisions based on the provided reasons.
     */
    virtual fun_status_t ActionLockScreen(reasons_t reason); ///< Lock screen action
    virtual fun_status_t ActionSignedOut(reasons_t reason); ///< Signed out action
    virtual fun_status_t ActionWarning(reasons_t reason); ///< Warning action
    virtual fun_status_t ActionError(reasons_t reason); ///< Error action
    virtual fun_status_t NoAction(reasons_t reason); ///< No action

    /**
     * @brief System actions reasons.
     *
     * These methods provide specific reasons for the system actions.
     */
    virtual fun_status_t ReasonWrongUser(); ///< Wrong user detected
    virtual fun_status_t ReasonNoFace(); ///< No face detected
    virtual fun_status_t ReasonPhoneDetection(); ///< Phone detection issue
    virtual fun_status_t ReasonSpoofImage(); ///< Spoof image detected
    virtual fun_status_t ReasonEmpty(); ///< Empty Reason detected
    
    virtual fun_status_t ReasonConnectToInternet(); ///< Internet connection issue
    virtual fun_status_t ReasonCameraNotAttach(); ///< Camera not attached
    virtual fun_status_t ReasonCableRemove(); ///< Cable removed
    virtual fun_status_t ReasonCannotConnectToServer();
    virtual fun_status_t ReasonCannotStartCamera();
    virtual fun_status_t ReasonPauseClient();
    virtual fun_status_t ReasonResumeClient();
    virtual fun_status_t ReasonBlockedClient();
    virtual fun_status_t ReasonClientNotAvailable();

public:
    /**
     * @brief Default constructor.
     */
    ActionManager();

    /**
     * @brief Constructor with threshold values.
     *
     * @param lock_screen_wrong_user_threshold Threshold for detecting wrong user attempts
     * @param lock_screen_no_face_threshold   Threshold for detecting no face detected
     * @param signed_out_spoof_image_threshold  Threshold for spoof image detection
     */
    ActionManager(uint16_t lock_screen_wrong_user_threshold, uint16_t lock_screen_no_face_threshold, uint16_t signed_out_spoof_image_threshold,uint16_t error_cable_remove_threshold);

    /**
     * @brief Takes a decision based on the provided action message.
     *
     * @param action_message The action message to process
     * @return The status of the decision
     */
    virtual fun_status_t TakeDecisionAction(std::string action_message);

    /**
     * @brief Sets the threshold for detecting wrong user attempts.
     *
     * @param lock_screen_wrong_user_threshold Threshold value
     * @return The new threshold value
     */
    fun_status_t SetLockScreenWrongUserThreshold(uint16_t lock_screen_wrong_user_threshold);

    /**
     * @brief Sets the threshold for detecting no face detected.
     *
     * @param lock_screen_no_face_threshold   Threshold value
     * @return The new threshold value
     */
    fun_status_t SetLockScreenNoFaceThreshold(uint16_t lock_screen_no_face_threshold);

    /**
     * @brief Sets the threshold for spoof image detection.
     *
     * @param signed_out_spoof_image_threshold  Threshold value
     * @return The new threshold value
     */
    fun_status_t SetSignedOutSpoofImageThreshold(uint16_t signed_out_spoof_image_threshold);
};

#endif // ACTIONMANAGER_HPP