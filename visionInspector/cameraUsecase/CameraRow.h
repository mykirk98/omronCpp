#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "CameraDescriptor.h"
#include "CameraFormat.h"
#include "CameraStatus.h"

/**
 * @brief A line of the list of cameras.
 */
struct CameraRow
{
    CameraDescriptor camera;                   ///< The camera
    int iPortNumber = 0;                       ///< Number of the port that the camera was found on, from 1
    CameraStatus status = CameraStatus::Found; ///< How the camera is doing
    bool bChecked = false;                     ///< A person wants the camera to be connected
    std::optional<CameraFormat> format;        ///< Format of the images, or nothing until the camera was connected

    bool operator==(const CameraRow&) const = default;
};

/**
 * @brief How well the images of a connected camera arrive.
 */
struct CameraStats
{
    std::string sSerialNumber;      ///< Serial number of the camera
    double receivedPerSecond = 0.0; ///< Images per second that arrived in the last seconds
    uint64_t lostCount = 0;         ///< Images that the camera sent and the computer did not receive whole
};

/**
 * @brief How much the cameras of one port send.
 */
struct PortLoad
{
    int iPortNumber = 0;                          ///< Number of the port, from 1
    double megabitsPerSecond = 0.0;               ///< Images that arrived in the last seconds, in Mbit/s
    std::optional<double> limitMegabitsPerSecond; ///< Speed of the link in Mbit/s, or nothing when it is not known
};
