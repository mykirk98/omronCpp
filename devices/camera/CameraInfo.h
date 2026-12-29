#pragma once

#include <cstdint>
#include <optional>
#include <string>

/**
 * @brief A camera that was found on the network, whether it is connected or not.
 */
struct CameraInfo
{
    std::string sSerialNumber; ///< Serial number the camera reports
    std::string sModelName;    ///< Name that the maker gave the model
    std::string sTableName;    ///< Name in `CAMERA_MAP`, empty for a camera that is not in it
    std::string sPortId;       ///< ID of the `NetworkPort` that found the camera
    bool bInUse = false;       ///< Whether another program controls the camera, so that no connection is possible
};

/**
 * @brief A network adapter of this computer that found a camera.
 */
struct NetworkPort
{
    std::string sId;                           ///< ID that the SDK gives the adapter, which no other one has
    std::string sName;                         ///< Name that the operating system gives the adapter
    std::optional<uint64_t> linkBitsPerSecond; ///< Speed of the cable, if it is known
};
