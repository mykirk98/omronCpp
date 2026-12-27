#include "Notice.h"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ILogger.h"
#include "LogEvent.h"
#include "Mode.h"

namespace
{
/**
 * @brief One function for each type of notice. A type without its function does not compile.
 */
template <typename... Functions>
struct Overloaded : Functions...
{
    using Functions::operator()...;
};

/**
 * @brief What every notice of one type has in common.
 */
struct NoticeKind
{
    std::string_view event; ///< Name in the log
    bool bError = false;    ///< It is about an error, not only information
};
} // namespace

/** @brief Look up what a notice has in common with the others of its type. */
static NoticeKind GetKind(const Notice& notice) noexcept
{
    return std::visit(
        Overloaded{
            [](const CameraNotFound&) { return NoticeKind{.event = "camera_not_found", .bError = true}; },
            [](const CameraNotConnected&) { return NoticeKind{.event = "camera_not_connected", .bError = true}; },
            [](const ImageNotArrived&) { return NoticeKind{.event = "image_not_arrived", .bError = true}; },
            [](const LightNotResponding&) { return NoticeKind{.event = "light_not_responding", .bError = true}; },
            [](const ImageNotSaved&) { return NoticeKind{.event = "image_not_saved", .bError = true}; },
            [](const DiskSpaceLow&) { return NoticeKind{.event = "disk_space_low", .bError = true}; },
            [](const ResultNotSaved&) { return NoticeKind{.event = "result_not_saved", .bError = true}; },
            [](const ImagesUnreadable&) { return NoticeKind{.event = "images_unreadable", .bError = false}; },
            [](const FolderHasNoImages&) { return NoticeKind{.event = "folder_has_no_images", .bError = false}; },
            [](const LastFolderMissing&) { return NoticeKind{.event = "last_folder_missing", .bError = false}; },
            [](const ReferenceUnreadable&) { return NoticeKind{.event = "reference_unreadable", .bError = false}; },
            [](const SettingsUnreadable&) { return NoticeKind{.event = "settings_unreadable", .bError = false}; },
            [](const UnexpectedError&) { return NoticeKind{.event = "unexpected_error", .bError = true}; },
        },
        notice);
}

/** @brief Name a mode the way the settings file does. */
static std::string GetModeName(Mode mode)
{
    return mode == Mode::Live ? "live" : "dataset";
}

/** @brief Read the values of a notice under their names in the log. */
static std::vector<LogField> GetFields(const Notice& notice)
{
    using Fields = std::vector<LogField>;

    return std::visit(
        Overloaded{
            [](const CameraNotFound&) { return Fields{}; },
            [](const CameraNotConnected& value) { return Fields{{.key = "camera", .sValue = value.sCameraName}}; },
            [](const ImageNotArrived& value) { return Fields{{.key = "captured_count", .sValue = std::to_string(value.capturedCount)}}; },
            [](const LightNotResponding&) { return Fields{}; },
            [](const ImageNotSaved& value) { return Fields{{.key = "folder", .sValue = value.folder.string()}}; },
            [](const DiskSpaceLow& value) { return Fields{{.key = "available_bytes", .sValue = std::to_string(value.availableBytes)}}; },
            [](const ResultNotSaved& value) { return Fields{{.key = "folder", .sValue = value.folder.string()}}; },
            [](const ImagesUnreadable& value) { return Fields{{.key = "unreadable_count", .sValue = std::to_string(value.unreadableCount)},
                                                              {.key = "inspected_count", .sValue = std::to_string(value.inspectedCount)}}; },
            [](const FolderHasNoImages&) { return Fields{}; },
            [](const LastFolderMissing& value) { return Fields{{.key = "folder", .sValue = value.folder.string()}}; },
            [](const ReferenceUnreadable& value) { return Fields{{.key = "mode", .sValue = GetModeName(value.mode)}}; },
            [](const SettingsUnreadable&) { return Fields{}; },
            [](const UnexpectedError& value) { return Fields{{.key = "log_file", .sValue = value.logFile.string()}}; },
        },
        notice);
}

bool IsErrorNotice(const Notice& notice) noexcept
{
    return GetKind(notice).bError;
}

void LogNotice(ILogger& logger, const Notice& notice, std::string_view cause)
{
    std::vector<LogField> fields = GetFields(notice);
    fields.push_back({.key = "cause", .sValue = std::string{cause}});

    LogEvent(logger, IsErrorNotice(notice) ? LogLevel::Error : LogLevel::Warn, GetKind(notice).event, fields);
}
