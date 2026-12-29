#pragma once

#include <string_view>

/**
 * @brief The part of the program that the window shows. What the other one does goes on.
 */
enum class Workspace
{
    Inspect, ///< Inspection of images
    Camera   ///< View and control of the cameras
};

/**
 * @brief Name a workspace the way the settings file does.
 * @param workspace Workspace to name.
 * @return Name in lower case, never empty.
 */
[[nodiscard]] std::string_view GetWorkspaceName(Workspace workspace) noexcept;
