#pragma once

#include <string>

/**
 * @brief Why a camera did not do what it was asked to do.
 */
enum class CameraFailureKind
{
    TimedOut, ///< The camera did not answer in time
    Stopped,  ///< The caller stopped waiting
    Failed    ///< The camera or the SDK reported an error
};

/**
 * @brief Failure of a camera, for the caller to handle and log.
 */
struct CameraFailure
{
    CameraFailureKind kind = CameraFailureKind::Failed; ///< What went wrong
    std::string sCause;                                 ///< Description that the SDK gave
};
