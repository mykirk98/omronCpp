#pragma once

#include <QString>

#include "CameraSettings.h"

/**
 * @brief Name a setting of a camera the way the screen does.
 * @param setting Setting to name.
 * @return Name without a particle after it.
 */
[[nodiscard]] QString GetSettingName(CameraSetting setting);

/**
 * @brief Write a value of a setting for a person to read.
 * @param setting Setting of the value.
 * @param value Value that the camera uses, in the unit of the setting; for a frame rate, the one that `tuning::GetAdjustable` gives.
 * @return Value with its unit, where it has one, and with a point before the fraction in every language.
 */
[[nodiscard]] QString GetSettingText(CameraSetting setting, double value);
