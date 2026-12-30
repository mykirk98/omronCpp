#include "CameraTuning.h"

#include <chrono>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraPreset.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "IClock.h"
#include "ILogger.h"
#include "LocalTime.h"
#include "LogEvent.h"
#include "PresetShelf.h"
#include "SettingRules.h"

namespace
{
/**
 * @brief A value of a preset for a camera.
 */
struct WantedValue
{
    CameraSetting setting = CameraSetting::Exposure; ///< Setting to change
    double value = 0.0;                              ///< Value in the unit of the setting
};
} // namespace

/** @brief List the values of a preset that a camera with these settings has, in the order in which it needs them. */
static std::vector<WantedValue> ListValues(const PresetData& data, const CameraSettings& settings)
{
    // The exposure time comes before the frame rate, because a long one leaves no time for a high frame rate.
    std::vector<WantedValue> values{{.setting = CameraSetting::Exposure, .value = data.exposureMs},
                                    {.setting = CameraSetting::Gain, .value = data.gainDb},
                                    {.setting = CameraSetting::FrameRate, .value = static_cast<double>(data.iFramesPerSecond)}};
    // Another program can set a color camera to send grey images, and then it has no white balance.
    if (data.balance && settings.balance)
    {
        values.push_back({.setting = CameraSetting::BalanceRed, .value = data.balance->red});
        values.push_back({.setting = CameraSetting::BalanceBlue, .value = data.balance->blue});
    }

    return values;
}

/** @brief Tell whether a camera refuses a frame rate that it uses already as far as a person sees, because a long exposure time leaves it slightly less. */
static bool IsRefusedButUsed(CameraSetting setting, const SettingValue& current, double value) noexcept
{
    return setting == CameraSetting::FrameRate && !tuning::IsAccepted(current, value) && tuning::GetWholeFrameRate(current.value) == value;
}

/** @brief Get the frame rate that a camera was given, without the small difference to the one that it uses. */
static int GetFrameRate(const CCheckedCamera& camera) noexcept
{
    return tuning::GetWholeFrameRate(camera.GetSettings().frameRate.value);
}

/** @brief Put the values that a camera uses under a name. */
static PresetData MakePresetData(const CCheckedCamera& camera, const std::string& sName, const LocalTime& savedAt)
{
    const CameraSettings& settings = camera.GetSettings();
    return {.sModel = camera.GetCamera().sModelName,
            .sName = sName,
            .exposureMs = settings.exposure.value,
            .gainDb = settings.gain.value,
            .iFramesPerSecond = static_cast<int>(tuning::GetAdjustable(CameraSetting::FrameRate, settings.frameRate).value),
            .balance = settings.balance.transform([](const WhiteBalance& balance) { return PresetBalance{.red = balance.red.value, .blue = balance.blue.value}; }),
            .savedAt = savedAt};
}

CCameraTuning::CCameraTuning(CCameraRoster& roster, CPresetShelf& presets, CCameraNoticeBoard& notices, const IClock& clock, ILogger& logger)
    : m_roster{roster},
      m_presets{presets},
      m_notices{notices},
      m_clock{clock},
      m_logger{logger}
{
}

std::vector<CCameraPreset> CCameraTuning::StartUp()
{
    if (const std::expected<void, std::string> loaded = m_presets.Load(); !loaded)
    {
        m_notices.Show(PresetsUnreadable{}, loaded.error());
    }

    return m_presets.GetAll();
}

void CCameraTuning::Set(const std::string& sSerialNumber, CameraSetting setting, double value, std::chrono::steady_clock::time_point now)
{
    m_roster.Use(sSerialNumber, [&](CCheckedCamera& camera) {
        const int iFrameRateBefore = GetFrameRate(camera);
        // A long exposure time lowers the frame rate too, but only until it is short again.
        if (Change(camera, setting, value) && setting == CameraSetting::FrameRate && GetFrameRate(camera) < iFrameRateBefore)
        {
            CountLostImagesAnew(camera, now);
        }
    });
}

void CCameraTuning::HalveFrameRate(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now)
{
    m_roster.Use(sSerialNumber, [&](CCheckedCamera& camera) {
        // Also when it was 1 before and stays so, because a person has answered the notice.
        if (Change(camera, CameraSetting::FrameRate, tuning::HalveFrameRate(camera.GetSettings().frameRate.value)))
        {
            CountLostImagesAnew(camera, now);
        }
    });
}

void CCameraTuning::BalanceOnce(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now)
{
    m_roster.Use(sSerialNumber, [&](CCheckedCamera& camera) {
        if (const std::expected<void, CameraError> started = camera.StartBalance(now); !started)
        {
            ShowNotChanged(camera, CameraSetting::BalanceRed, started.error());
        }
    });
}

void CCameraTuning::StopBalance(const std::string& sSerialNumber)
{
    // A camera that does not stop is still shown as adjusting, so a person sees it and can try again.
    m_roster.Use(sSerialNumber, [](CCheckedCamera& camera) { static_cast<void>(camera.StopBalance()); });
}

void CCameraTuning::LoadPreset(const std::string& sSerialNumber, const std::string& sPresetName, std::chrono::steady_clock::time_point now)
{
    m_roster.Use(sSerialNumber, [&](CCheckedCamera& camera) {
        const int iFrameRateBefore = GetFrameRate(camera);
        const PresetData& data = m_presets.Find(camera.GetCamera().sModelName, sPresetName)->GetData();
        for (const WantedValue& wanted : ListValues(data, camera.GetSettings()))
        {
            const std::expected<void, CameraError> result = LoadValue(camera, sPresetName, wanted.setting, wanted.value);
            if (!result && result.error().kind == CameraErrorKind::TimedOut)
            {
                // Every further value would cost the time that a person waits.
                return;
            }
        }

        // Seen over the whole preset, because its exposure time can lower or raise the frame rate before that is sent.
        if (GetFrameRate(camera) < iFrameRateBefore)
        {
            CountLostImagesAnew(camera, now);
        }

        LogEvent(m_logger, LogLevel::Info, "preset_loaded", {{.key = "preset", .sValue = sPresetName}, {.key = "camera", .sValue = GetCameraName(camera.GetCamera())}});
    });
}

std::optional<std::vector<CCameraPreset>> CCameraTuning::SavePreset(const std::string& sSerialNumber, const std::string& sName)
{
    std::optional<PresetData> data;
    std::vector<LogField> fields{{.key = "preset", .sValue = presets::TrimName(sName)}};
    m_roster.Use(sSerialNumber, [&](CCheckedCamera& camera) {
        data = MakePresetData(camera, sName, m_clock.Now());
        fields.push_back({.key = "camera", .sValue = GetCameraName(camera.GetCamera())});
    });
    if (!data)
    {
        return std::nullopt;
    }

    // Other threads can use the camera again while the file is written.
    const std::expected<void, std::string> saved = CCameraPreset::Create(std::move(*data))
                                                       .transform_error([](const std::string& sWrongValue) { return std::format("{} is not valid", sWrongValue); })
                                                       .and_then([this](const CCameraPreset& preset) { return m_presets.Save(preset); });
    if (!saved)
    {
        fields.push_back({.key = "cause", .sValue = saved.error()});
        LogEvent(m_logger, LogLevel::Error, "preset_not_saved", fields);
        return std::nullopt;
    }

    LogEvent(m_logger, LogLevel::Info, "preset_saved", fields);
    return m_presets.GetAll();
}

std::expected<void, CameraError> CCameraTuning::Change(CCheckedCamera& camera, CameraSetting setting, double value)
{
    if (IsRefusedButUsed(setting, *tuning::FindValue(camera.GetSettings(), setting), value))
    {
        return {};
    }

    // Any other frame rate is sent even when the camera uses it already. It may do so only because of a long exposure
    // time, and would go back to a higher one with a short one.
    std::expected<void, CameraError> result = camera.Change(setting, value, ChangedBy::User);
    if (!result)
    {
        ShowNotChanged(camera, setting, result.error());
    }

    return result;
}

std::expected<void, CameraError> CCameraTuning::LoadValue(CCheckedCamera& camera, const std::string& sPresetName, CameraSetting setting, double value)
{
    // Read again after each value before this one, which can have changed the range.
    const SettingValue& current = *tuning::FindValue(camera.GetSettings(), setting);
    if (!tuning::IsAccepted(current, value) && !IsRefusedButUsed(setting, current, value))
    {
        m_notices.Show(PresetValueOutOfRange{.sPresetName = sPresetName, .setting = setting, .camera = camera.GetCamera()},
                       std::format("{} is not between {} and {}", value, current.minimum, current.maximum));
        return {};
    }

    return Change(camera, setting, value);
}

void CCameraTuning::CountLostImagesAnew(CCheckedCamera& camera, std::chrono::steady_clock::time_point now)
{
    camera.ResetLostCount(now);
    m_notices.ResolveImagesNotReceived(camera.GetCamera().sSerialNumber);
}

void CCameraTuning::ShowNotChanged(const CCheckedCamera& camera, CameraSetting setting, const CameraError& error)
{
    const double usedValue = tuning::GetShownValue(setting, *tuning::FindValue(camera.GetSettings(), setting));
    m_notices.Show(CameraValueNotChanged{.camera = camera.GetCamera(), .setting = setting, .usedValue = usedValue}, error.sCause);
}
