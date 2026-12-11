/**
 * @file CameraAllowlist.hpp
 * @brief Strict camera allowlist: only the configured USB camera may be present
 * @author Mirando Team
 * @version 1.0
 * @date 2026
 *
 * Every video capture device that Media Foundation or DirectShow lists is sorted into
 * allowed, foreign or unreadable. A device is allowed only when its device interface path
 * is on the USB bus and its hardware part is exactly the configured VID, PID and interface
 * (CAMERA_ALLOWED_VID / _PID / _MI in Config.hpp). The friendly name is never trusted: any
 * device can be renamed. Anything else is foreign: other webcams, DirectShow virtual
 * cameras (no device path), Media Foundation virtual cameras (\\?\swd#...), root-enumerated
 * virtual drivers (\\?\root#...) and remote desktop cameras.
 *
 * The classifier is portable and works on wide strings only; listing the devices is
 * Windows only.
 */

#ifndef CAMERA_ALLOWLIST_HPP
#define CAMERA_ALLOWLIST_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace camera_allowlist
{
/// Which API listed the device
enum class Source : uint8_t
{
    MediaFoundation,
    DirectShow
};

enum class Verdict : uint8_t
{
    Allowed,   ///< USB device with exactly the allowed VID, PID and interface
    Foreign,   ///< Read cleanly and does not match (includes devices with no device path)
    Unreadable ///< Its identity could not be read; never trusted, confirmed over several scans
};

/// The camera that is allowed, as lowercase hex digits (e.g. vid "2e03", pid "2205", mi "00")
struct Rule
{
    std::wstring vid;
    std::wstring pid;
    std::wstring mi;
};

/// One device as an API listed it
struct Entry
{
    Source source;
    bool readable;     ///< false: its properties could not be read
    std::wstring path; ///< Device interface path; empty for a software (virtual) DirectShow filter
    std::wstring name; ///< Friendly name, for logs only
};

/// The rule built from Config.hpp
Rule ConfiguredRule();

/// Sorts one device. Compares case-insensitively, token by token, never by substring.
Verdict Classify(const Entry &entry, const Rule &rule);

/// Key that is the same for one physical device in both APIs (they list it under different
/// interface class GUIDs): "bus#hardware#instance", lowercase. Falls back to the whole
/// lowercase path when it does not have that shape.
std::wstring DeviceKey(const std::wstring &path);

/// Result of sorting every listed device
struct Evaluation
{
    std::size_t allowed_devices = 0; ///< Distinct physical devices that are allowed
    std::vector<Entry> foreign;      ///< Every foreign entry
    std::size_t unreadable = 0;      ///< Entries whose identity could not be read

    /// A device was positively identified as not allowed, or the allowed camera is there twice
    bool Violation() const { return !foreign.empty() || allowed_devices > 1; }
};

Evaluation Evaluate(const std::vector<Entry> &entries, const Rule &rule);

/// UTF-8 for logs
std::string ToUtf8(const std::wstring &text);

/// One line describing a device, for logs
std::string Describe(const Entry &entry);

#ifdef _WIN32
/// Devices listed by both APIs
struct ScanResult
{
    bool mf_ok = false;          ///< Media Foundation listing succeeded
    bool dshow_ok = false;       ///< DirectShow listing succeeded
    std::size_t mf_count = 0;    ///< Video devices Media Foundation listed
    std::vector<Entry> entries;  ///< Media Foundation entries, then DirectShow entries

    bool Ok() const { return mf_ok && dshow_ok; }
};

/// Lists every video capture device through Media Foundation and DirectShow.
/// Initializes COM on the calling thread the first time (never uninitialized).
ScanResult Scan();

/**
 * @brief DirectShow index of the allowed camera, as OpenCV's CAP_DSHOW backend counts them
 * (every moniker of the video input category, in enumeration order).
 * @param key_out Its DeviceKey, to check after opening that the index still points to it
 * @return The index, or -1 when the allowed camera is not there, is there twice, or the
 *         listing failed
 */
int FindAllowedDirectShowIndex(const Rule &rule, std::wstring &key_out);
#endif
} // namespace camera_allowlist

#endif // CAMERA_ALLOWLIST_HPP
