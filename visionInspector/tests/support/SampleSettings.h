#pragma once

#include <gmock/gmock.h>

#include "Sensitivity.h"
#include "Settings.h"

/**
 * @brief Make a sensitivity from a level that is known to be valid.
 * @param iLevel Level from `CSensitivity::LOWEST` to `CSensitivity::HIGHEST`.
 * @return Sensitivity of that level.
 * @throws std::bad_optional_access The level is outside the range.
 */
[[nodiscard]] CSensitivity MakeSensitivity(int iLevel);

/**
 * @brief Make settings of which every value differs from the initial one.
 * @return Settings of a program that was used before; the folder and the camera need not exist.
 */
[[nodiscard]] Settings MakeUsedSettings();

/**
 * @brief Match settings by all their values.
 * @param expected Settings to compare with.
 * @return Matcher that needs every value to be equal.
 */
[[nodiscard]] testing::Matcher<const Settings&> Equals(const Settings& expected);
