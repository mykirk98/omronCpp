#pragma once

#include <cstddef>

#include "Mode.h"

/**
 * @brief What decides which buttons can be pressed. The list and the reference are those of the current mode.
 */
struct ScreenState
{
    Mode mode = Mode::Dataset;    ///< Current mode
    bool bCameraSdk = false;      ///< The program was built with the camera SDK
    bool bInspecting = false;     ///< An inspection runs, from its start until it ends or stops, connecting to the camera included
    bool bSearching = false;      ///< A search for cameras runs
    bool bCameraSelected = false; ///< A camera is selected
    bool bReference = false;      ///< The current mode has a reference
    size_t imageCount = 0;        ///< Number of images in the list
    size_t inspectedCount = 0;    ///< Number of images in the list that have a verdict, unreadable ones included
};

/**
 * @brief Buttons that can be pressed now. An image in the list has no field, because it can be selected at any time.
 */
struct AllowedActions
{
    bool bChangeMode = false;     ///< Change the mode, where the live mode also needs `bEnterLive`
    bool bEnterLive = false;      ///< Change to the live mode
    bool bSelectFolder = false;   ///< Select the image folder
    bool bSelectCamera = false;   ///< Select a camera or search for cameras again
    bool bStart = false;          ///< Start an inspection
    bool bStop = false;           ///< Stop the inspection
    bool bChangeSettings = false; ///< Change the sensitivity or create a reference
    bool bReinspect = false;      ///< Judge the inspected images again
    bool bSaveResults = false;    ///< Save the results
};

/**
 * @brief Decide which buttons can be pressed.
 * @param state State of the program that the screen shows.
 * @return Whether each button can be pressed.
 */
[[nodiscard]] AllowedActions GetAllowedActions(const ScreenState& state) noexcept;
