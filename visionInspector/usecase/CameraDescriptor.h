#pragma once

#include <string>

/**
 * @brief A camera on the network, whether it is connected or not.
 */
struct CameraDescriptor
{
    std::string sSerialNumber; ///< Serial number, which no other camera has
    std::string sModelName;    ///< Name that the maker gave the model
    std::string sTableName;    ///< Name in the camera table, empty for a camera that is not in it

    bool operator==(const CameraDescriptor&) const = default;
};

/**
 * @brief Name a camera the way a person sees it.
 * @param camera Camera to name.
 * @return Name in the camera table, or `<model name> (<serial number>)` for a camera that is not in it.
 */
[[nodiscard]] std::string GetCameraName(const CameraDescriptor& camera);
