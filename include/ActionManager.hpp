#ifndef ACTIONMANAGER_HPP
#define ACTIONMANAGER_HPP

/**
 * @file ActionManager.hpp
 * @brief Provides an interface for managing system actions, including locking the screen and handling signed out cases.
 */

#include "Datatypes.hpp"
#include <mutex>
#include "WarningPopup.hpp"
#include <chrono>
#include <condition_variable>
#include <thread>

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

    /// Warns the user once half of the no-face threshold is reached; closed when a
    /// NoAction frame arrives (user is back) or when the screen is locked.
    WarningPopup att_no_face_popup{"لم يتم اكتشاف الوجه",
                                   "يرجى البقاء أمام الجهاز والنظر إلى الكاميرا."};
    bool att_no_face_popup_shown = false; ///< Shown once per no-face streak

    /// Same for the wrong-user threshold
    WarningPopup att_wrong_user_popup{"مستخدم غير معروف",
                                      "لم يتم التعرف عليك كمستخدم لهذا الجهاز. سيتم قفل الشاشة قريبًا."};
    bool att_wrong_user_popup_shown = false; ///< Shown once per wrong-user streak

    /* Local-fault countdown: a local fault (internet, cable, server, camera) found by this
     * client shows a countdown popup; when it reaches zero the fault's action (sign out or
     * lock) runs. It is cancelled once every active fault has cleared (ClearFault); the
     * sign-out faults (internet, cable, camera unplugged) cannot be cleared, so once one is
     * raised the sign out always happens.
     * The same reasons sent by the server act at once (Reason* handlers), as before. */
    static constexpr int LOCAL_FAULT_COUNTDOWN_SECONDS = 5;
    /** Countdown when the client finds the PC connected to the internet. Like the cable and
     * camera faults it cannot be cancelled (see kLocalFaults in ActionManager.cpp). */
    static constexpr int INTERNET_COUNTDOWN_SECONDS = 5;
    /* Sign-out grace (only reached by a sign-out fault marked cancellable in kLocalFaults;
     * currently none is): the time a sign-out fault may stay
     * active is LOCAL_FAULT_COUNTDOWN_SECONDS in total, not per occurrence. When one clears,
     * the time left is kept; a sign-out fault raised again resumes from it, so toggling a
     * fault cannot postpone the sign out forever. A full countdown is given again only after
     * SIGN_OUT_GRACE_RESET_SECONDS without a sign-out fault clearing. */
    static constexpr int SIGN_OUT_GRACE_RESET_SECONDS = 600;
    std::mutex att_fault_mutex;                ///< Guards the att_fault_* / att_signout_* members below
    std::condition_variable att_fault_cv;
    std::thread att_fault_thread;              ///< Runs FaultCountdownLoop, started on first fault
    bool att_fault_thread_stop = false;
    uint32_t att_active_faults = 0;            ///< Bit (1 << reason) per active fault
    bool att_fault_countdown_running = false;
    bool att_camera_not_allowed = false;       ///< The active camera fault is "not allowed", not "unplugged"
    std::chrono::steady_clock::time_point att_fault_deadline;
    std::string att_fault_popup_header;        ///< Popup text without the seconds line
    WarningPopup att_fault_popup{"تحذير أمني", ""};
    std::chrono::steady_clock::duration att_signout_grace_left = std::chrono::seconds(LOCAL_FAULT_COUNTDOWN_SECONDS);
    std::chrono::steady_clock::time_point att_signout_grace_saved_at; ///< When att_signout_grace_left was last saved

    void FaultCountdownLoop();

    /* Session end (sign out / lock): run on their own thread, one at a time. Before the
     * OS call, BeforeSessionEnd tells the server why, which may wait for its reply; the
     * WebSocket thread, where server actions arrive, cannot wait for that itself. */
    std::mutex att_session_end_mutex;          ///< Guards the att_session_end_* members below
    std::condition_variable att_session_end_cv;
    std::thread att_session_end_thread;        ///< Runs SessionEndLoop, started on first use
    bool att_session_end_stop = false;
    bool att_session_end_pending = false;      ///< A sign out / lock is waiting to run
    action_t att_session_end_action = NO_ACTION;
    reasons_t att_session_end_reason = REASON_EMPTY;

    void RequestSessionEnd(action_t action, reasons_t reason);
    void SessionEndLoop();
    fun_status_t SignOutNow();    ///< The OS sign out itself
    fun_status_t LockScreenNow(); ///< The OS screen lock itself
    /// Time a sign-out fault raised now gets. Caller holds att_fault_mutex.
    std::chrono::steady_clock::duration SignOutGrace(std::chrono::steady_clock::time_point now) const;


protected:
    /// Start (or join) the local-fault countdown for a fault this client found itself. Thread-safe.
    void StartFaultCountdown(reasons_t reason);
    /// Selects the camera popup wording for REASON_CAMERA_NOT_ATTACH. Call before
    /// StartFaultCountdown(REASON_CAMERA_NOT_ATTACH). Thread-safe.
    void SetCameraNotAllowed(bool not_allowed);
    /// The fault for this reason is gone; cancels the countdown when none remain. Thread-safe.
    void ClearFault(reasons_t reason);
    /// Forget the no-face / wrong-user / spoof streaks and close their popups (e.g. on a
    /// session lock or unlock, so a streak from before does not count after). Thread-safe.
    void ResetDetectionCounters();

    /**
     * @brief Common lock screen and signed out actions.
     *
     * These methods provide common reasons for lock screen and signed out cases.
     */
    fun_status_t __Signed_Out(reasons_t reason); ///< Signed out action (queued, see SessionEndLoop)
    fun_status_t __Lock_Screen(reasons_t reason); ///< Lock screen action (queued, see SessionEndLoop)

    /**
     * @brief Called on the session-end thread just before the user is signed out or the
     * screen is locked, e.g. to close the server connection with this action and reason.
     */
    virtual void BeforeSessionEnd(action_t action, reasons_t reason) {}

    /// Stops the session-end thread; a derived class whose BeforeSessionEnd uses its own
    /// members calls it in its destructor. Safe to call more than once.
    void StopSessionEndThread();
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

    virtual ~ActionManager();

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