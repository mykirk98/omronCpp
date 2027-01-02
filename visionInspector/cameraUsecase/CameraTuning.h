#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "CameraError.h"
#include "CameraPreset.h"
#include "CameraSettings.h"

class CCameraNoticeBoard;
class CCameraRoster;
class CCheckedCamera;
class CPresetShelf;
class IClock;
class ILogger;

/**
 * @brief Changes the settings of a camera for a person and keeps them as presets, but does nothing with a camera that is not `Connected` or while a set is being captured. Only one thread may use an object.
 */
class CCameraTuning final
{
public:
    /**
     * @param roster Gives the cameras; must outlive this object.
     * @param presets Keeps the presets; must outlive this object.
     * @param notices Shows what does not work; must outlive this object.
     * @param clock Tells when a preset is saved; must outlive this object.
     * @param logger Gets a line for each preset that was loaded, saved or not saved; must outlive this object.
     */
    CCameraTuning(CCameraRoster& roster, CPresetShelf& presets, CCameraNoticeBoard& notices, const IClock& clock, ILogger& logger);

    /**
     * @brief Load the presets when the program starts, or show `PresetsUnreadable` and go on without any.
     * @return Presets of every model, in no particular order.
     */
    [[nodiscard]] std::vector<CCameraPreset> StartUp();

    /**
     * @brief Send a value to a camera, or show `CameraValueNotChanged` when it does not take the value or does not answer.
     * @param sSerialNumber Serial number of the camera.
     * @param setting Setting to change; those of the white balance only for a camera that has one.
     * @param value New value in the unit of the setting; a whole frame rate that the camera uses already but would refuse is not sent.
     * @param now Time of this call, from which the lost images count from zero, without their `ImagesNotReceived`, when this lowers the frame rate.
     */
    void Set(const std::string& sSerialNumber, CameraSetting setting, double value, std::chrono::steady_clock::time_point now);

    /**
     * @brief Halve the frame rate of a camera, count its lost images from zero and remove its `ImagesNotReceived`, or only show `CameraValueNotChanged` when it does not take the lower one or does not answer.
     * @param sSerialNumber Serial number of the camera.
     * @param now Time of this call, from which the lost images count from zero, also when the frame rate was 1 and stays so.
     */
    void HalveFrameRate(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now);

    /**
     * @brief Let a color camera start to adjust its white balance once, or show `CameraValueNotChanged` for red when it does not start.
     * @param sSerialNumber Serial number of the camera.
     * @param now Time from which `CCheckedCamera::BALANCE_TIMEOUT` counts.
     */
    void BalanceOnce(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now);

    /**
     * @brief Let a camera give up adjusting its white balance and keep what it found so far, without a notice even when it goes on.
     * @param sSerialNumber Serial number of the camera.
     */
    void StopBalance(const std::string& sSerialNumber);

    /**
     * @brief Send the values of a preset to a camera until it stops answering, and show a `PresetValueOutOfRange` or a `CameraValueNotChanged` for each one that it does not take, the last of which stays visible.
     * @param sSerialNumber Serial number of the camera.
     * @param sPresetName Name of a saved preset for the model of the camera.
     * @param now Time of this call, from which the lost images count from zero, without their `ImagesNotReceived`, when the preset lowers the frame rate.
     */
    void LoadPreset(const std::string& sSerialNumber, const std::string& sPresetName, std::chrono::steady_clock::time_point now);

    /**
     * @brief Save the values that a camera uses as a preset for its model, in place of the one with the same name.
     * @param sSerialNumber Serial number of the camera.
     * @param sName Name of the preset, which may have blanks at its ends.
     * @return Presets of every model after that, or nothing when the camera is not `Connected`, a set is being captured or the preset could not be saved, of which only the last is logged and none is shown.
     */
    [[nodiscard]] std::optional<std::vector<CCameraPreset>> SavePreset(const std::string& sSerialNumber, const std::string& sName);

private:
    /** @brief Send a value on behalf of a person, unless it is a frame rate that the camera uses already but would refuse, or show that it did not change. */
    [[nodiscard]] std::expected<void, CameraError> Change(CCheckedCamera& camera, CameraSetting setting, double value);

    /** @brief Send a value of a preset, or show that the camera does not take it, which is an error only when the camera was asked. */
    [[nodiscard]] std::expected<void, CameraError> LoadValue(CCheckedCamera& camera, const std::string& sPresetName, CameraSetting setting, double value);

    /** @brief Count the lost images of a camera from zero and remove the notice about them. */
    void CountLostImagesAnew(CCheckedCamera& camera, std::chrono::steady_clock::time_point now);

    /** @brief Show that a setting did not change, with the value that the camera uses. */
    void ShowNotChanged(const CCheckedCamera& camera, CameraSetting setting, const CameraError& error);

    CCameraRoster& m_roster;
    CPresetShelf& m_presets;
    CCameraNoticeBoard& m_notices;
    const IClock& m_clock;
    ILogger& m_logger;
};
