#include "CameraDescriptor.h"

#include <format>
#include <string>

std::string GetCameraName(const CameraDescriptor& camera)
{
    if (!camera.sTableName.empty())
    {
        return camera.sTableName;
    }

    return std::format("{} ({})", camera.sModelName, camera.sSerialNumber);
}
