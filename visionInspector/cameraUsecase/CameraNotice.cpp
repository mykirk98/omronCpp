#include "CameraNotice.h"

#include <format>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraSettings.h"
#include "ILogger.h"
#include "LogEvent.h"
#include "Overloaded.h"

namespace
{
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
static NoticeKind GetKind(const CameraNotice& notice) noexcept
{
    return std::visit(
        Overloaded{
            [](const CameraNotFound&) { return NoticeKind{.event = "camera_not_found", .bError = true}; },
            [](const CameraNotConnected&) { return NoticeKind{.event = "camera_not_connected", .bError = true}; },
            [](const PixelFormatNotSupported&) { return NoticeKind{.event = "pixel_format_not_supported", .bError = true}; },
            [](const CameraLost&) { return NoticeKind{.event = "camera_lost", .bError = true}; },
            [](const ImagesNotReceived&) { return NoticeKind{.event = "images_not_received", .bError = false}; },
            [](const CameraValueNotChanged&) { return NoticeKind{.event = "camera_value_not_changed", .bError = true}; },
            [](const WhiteBalanceNotDone&) { return NoticeKind{.event = "white_balance_not_done", .bError = false}; },
            [](const PresetValueOutOfRange&) { return NoticeKind{.event = "preset_value_out_of_range", .bError = false}; },
            [](const SetImageNotArrived&) { return NoticeKind{.event = "set_image_not_arrived", .bError = true}; },
            [](const SetNotSaved&) { return NoticeKind{.event = "set_not_saved", .bError = true}; },
            [](const SetNotCaptured&) { return NoticeKind{.event = "set_not_captured", .bError = true}; },
            [](const DiskSpaceLow&) { return NoticeKind{.event = "disk_space_low", .bError = true}; },
            [](const PresetsUnreadable&) { return NoticeKind{.event = "presets_unreadable", .bError = false}; },
            [](const UnexpectedError&) { return NoticeKind{.event = "unexpected_error", .bError = true}; },
        },
        notice);
}

/** @brief Name the value of a setting as the log does. */
static std::string_view GetValueName(CameraSetting setting) noexcept
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return "exposure_ms";
    case CameraSetting::Gain:
        return "gain_db";
    case CameraSetting::FrameRate:
        return "frames_per_second";
    case CameraSetting::BalanceRed:
        return "balance_red";
    case CameraSetting::BalanceBlue:
        return "balance_blue";
    }

    return "unknown";
}

/** @brief Put names into one text with a comma between them. */
static std::string JoinNames(const std::vector<std::string>& names)
{
    std::string sJoined;
    for (const std::string& sName : names)
    {
        sJoined.append(sJoined.empty() ? "" : ", ").append(sName);
    }

    return sJoined;
}

/** @brief Read the values of a notice under their names in the log. */
static std::vector<LogField> GetFields(const CameraNotice& notice)
{
    using Fields = std::vector<LogField>;

    return std::visit(
        Overloaded{
            [](const CameraNotFound&) { return Fields{}; },
            [](const CameraNotConnected& value) { return Fields{{.key = "camera", .sValue = value.sCameraName}}; },
            [](const PixelFormatNotSupported& value) { return Fields{{.key = "camera", .sValue = GetCameraName(value.camera)},
                                                                     {.key = "pixel_format", .sValue = value.sPixelFormat}}; },
            [](const CameraLost& value) { return Fields{{.key = "camera", .sValue = GetCameraName(value.camera)}}; },
            [](const ImagesNotReceived& value) { return Fields{{.key = "camera", .sValue = GetCameraName(value.camera)},
                                                               {.key = "lost_count", .sValue = std::to_string(value.lostCount)}}; },
            [](const CameraValueNotChanged& value) { return Fields{{.key = "camera", .sValue = GetCameraName(value.camera)},
                                                                   {.key = "name", .sValue = std::string{GetValueName(value.setting)}},
                                                                   {.key = "used_value", .sValue = std::format("{}", value.usedValue)}}; },
            [](const WhiteBalanceNotDone& value) { return Fields{{.key = "camera", .sValue = GetCameraName(value.camera)}}; },
            [](const PresetValueOutOfRange& value) { return Fields{{.key = "preset", .sValue = value.sPresetName},
                                                                   {.key = "name", .sValue = std::string{GetValueName(value.setting)}},
                                                                   {.key = "camera", .sValue = GetCameraName(value.camera)}}; },
            [](const SetImageNotArrived& value) { return Fields{{.key = "set", .sValue = std::to_string(value.setNumber)},
                                                                {.key = "cameras", .sValue = JoinNames(value.cameraNames)},
                                                                {.key = "saved_count", .sValue = std::to_string(value.savedCount)}}; },
            [](const SetNotSaved& value) { return Fields{{.key = "set", .sValue = std::to_string(value.setNumber)},
                                                         {.key = "folder", .sValue = value.folder.string()}}; },
            [](const SetNotCaptured&) { return Fields{}; },
            [](const DiskSpaceLow& value) { return Fields{{.key = "available_bytes", .sValue = std::to_string(value.availableBytes)}}; },
            [](const PresetsUnreadable&) { return Fields{}; },
            [](const UnexpectedError& value) { return Fields{{.key = "log_file", .sValue = value.logFile.string()}}; },
        },
        notice);
}

bool IsErrorCameraNotice(const CameraNotice& notice) noexcept
{
    return GetKind(notice).bError;
}

void LogCameraNotice(ILogger& logger, const CameraNotice& notice, std::string_view cause)
{
    std::vector<LogField> fields = GetFields(notice);
    fields.push_back({.key = "cause", .sValue = std::string{cause}});

    LogEvent(logger, IsErrorCameraNotice(notice) ? LogLevel::Error : LogLevel::Warn, GetKind(notice).event, fields);
}
