#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "Mode.h"
#include "Sensitivity.h"
#include "Workspace.h"

/**
 * @brief What the program remembers after it ends, for the next start. The initial values are those of the very first start.
 */
struct Settings
{
    Mode mode = Mode::Dataset;                          ///< Mode that was used last
    std::optional<std::filesystem::path> datasetFolder; ///< Full path of the image folder, or nothing when none was selected
    std::optional<std::string> cameraSerial;            ///< Serial number of the camera that a person used last, or nothing
    CSensitivity sensitivity;                           ///< Sensitivity of both modes
    Workspace workspace = Workspace::Inspect;           ///< Workspace that was used last
};
