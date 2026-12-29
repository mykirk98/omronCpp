#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "CameraDescriptor.h"

/**
 * @brief A camera that a search found, with the port that it was found on.
 */
struct FoundCamera
{
    CameraDescriptor camera; ///< The camera
    std::string sPortId;     ///< `PortInfo::sId` of the port that the camera was found on
    bool bInUse = false;     ///< Another program uses the camera
};

/**
 * @brief A network adapter of the computer that a camera was found on.
 */
struct PortInfo
{
    std::string sId;                           ///< Text that no other port has
    std::string sName;                         ///< Name whose order gives the ports their numbers
    std::optional<uint64_t> linkBitsPerSecond; ///< Speed of the link in bits per second, or nothing when it is not known
};

/**
 * @brief What one search for cameras found.
 */
struct NetworkSurvey
{
    std::vector<FoundCamera> cameras; ///< Cameras in no particular order, where one may appear more than once
    std::vector<PortInfo> ports;      ///< Ports that the cameras were found on
};
