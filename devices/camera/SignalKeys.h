#pragma once

#include <array>
#include <cstdint>

// Names of the keys, which are the same in a camera and in a network port.
inline constexpr const char* ACTION_DEVICE_KEY = "ActionDeviceKey"; // A camera takes it but never tells it.
inline constexpr const char* ACTION_GROUP_KEY = "ActionGroupKey";
inline constexpr const char* ACTION_GROUP_MASK = "ActionGroupMask";

/**
 * @brief Setting of a camera and of the network port that it is plugged into, which decides whether the camera obeys a signal of the port.
 */
struct SignalKey
{
    const char* pszNode; ///< Name of the setting
    int64_t value;       ///< Number that the camera and the port get
};

// A camera obeys when the device keys are equal, the group keys are equal and the masks have a bit in common.
inline constexpr std::array<SignalKey, 3> SIGNAL_KEYS{{{.pszNode = ACTION_DEVICE_KEY, .value = 0x56495349}, // Any number that no other program is likely to choose
                                                       {.pszNode = ACTION_GROUP_KEY, .value = 1},
                                                       {.pszNode = ACTION_GROUP_MASK, .value = 1}}};
