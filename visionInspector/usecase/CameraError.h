#pragma once

#include <string>

/**
 * @brief How something that a camera had to do ended without a result.
 */
enum class CameraErrorKind
{
    TimedOut, ///< The time for it was over
    Stopped,  ///< A stop was requested, which says nothing about the camera
    Failed    ///< Anything else went wrong
};

/**
 * @brief Why something that a camera had to do gave no result.
 */
struct CameraError
{
    CameraErrorKind kind = CameraErrorKind::Failed; ///< How it ended
    std::string sCause;                             ///< Cause for the log
};
