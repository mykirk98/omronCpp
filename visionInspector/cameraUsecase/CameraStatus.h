#pragma once

/**
 * @brief How a camera of the list is doing.
 */
enum class CameraStatus
{
    Found,      ///< It was found and is not connected
    Connecting, ///< It is checked, and the program is connecting to it
    Connected,  ///< Its images are arriving
    Lost,       ///< Its images stopped arriving, and the program tries to connect to it again
    InUse,      ///< Another program uses it
    Inspecting  ///< The inspection workspace uses it
};
