#pragma once

#include <optional>

#include "CameraStatus.h"

/**
 * @brief What decides which buttons of the camera workspace can be pressed.
 */
struct CameraScreenState
{
    bool bSearching = false;                    ///< A search for cameras runs
    std::optional<CameraStatus> selectedStatus; ///< How the selected camera is doing, or nothing when no camera is selected
    bool bBalancing = false;                    ///< The selected camera adjusts its white balance
};

/**
 * @brief Buttons of the camera workspace that can be pressed now. A camera can be selected at any time, so that has no field.
 */
struct CameraActions
{
    bool bFind = false;           ///< Search for cameras again
    bool bChangeSettings = false; ///< Move the sliders, and start or stop adjusting the white balance
    bool bUsePresets = false;     ///< Load a preset or save the settings as one
};

/**
 * @brief Decide which buttons of the camera workspace can be pressed.
 * @param state State of the camera workspace that the screen shows.
 * @return Whether each button can be pressed.
 */
[[nodiscard]] CameraActions GetCameraActions(const CameraScreenState& state) noexcept;

/**
 * @brief Tell whether the check of a camera in the list can be changed.
 * @param status How that camera is doing.
 * @param bSearching A search for cameras runs.
 */
[[nodiscard]] bool CanCheck(CameraStatus status, bool bSearching) noexcept;
