#pragma once

#include <string>

/**
 * @brief A camera that was found on the network, whether it is connected or not.
 */
struct CameraInfo
{
    std::string sSerialNumber; ///< Serial number the camera reports
    std::string sModelName;    ///< Name that the maker gave the model
    std::string sTableName;    ///< Name in `CAMERA_MAP`, empty for a camera that is not in it
};
