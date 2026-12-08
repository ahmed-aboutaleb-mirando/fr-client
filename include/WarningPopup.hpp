/**
 * @file WarningPopup.hpp
 * @brief Non-blocking, programmatically closable warning popup
 *
 * The popup runs on its own thread so the caller (WebSocket / state-machine
 * thread) never blocks while it is on screen. Show() is a no-op while a popup
 * is already open; Close() dismisses it from any thread. A popup closes
 * itself after 5 seconds.
 */

#ifndef WARNINGPOPUP_HPP
#define WARNINGPOPUP_HPP

#include <memory>
#include <mutex>
#include <string>

class WarningPopup
{
public:
    WarningPopup(std::string title, std::string text);
    ~WarningPopup();

    WarningPopup(const WarningPopup &) = delete;
    WarningPopup &operator=(const WarningPopup &) = delete;

    /// Show the popup if it is not already shown. Returns immediately.
    void Show();

    /// Close the popup if it is shown. Returns immediately.
    void Close();

    /// Change the text. Updates the popup in place if it is open (Windows only;
    /// on Linux the new text is used the next time the popup is shown).
    void SetText(const std::string &text);

    struct State; ///< Per-popup state shared with the popup thread

private:
    std::string att_title;
    std::string att_text;
    std::mutex att_mutex;
    std::shared_ptr<State> att_state; ///< State of the current popup, null if none
};

#endif // WARNINGPOPUP_HPP
