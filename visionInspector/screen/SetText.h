#pragma once

#include <cstddef>

#include <QString>

/**
 * @brief Write the number of a set of images for a person to read.
 * @param number Number of the set in its folder, from 1.
 * @return Number with zeros before it up to three digits, such as `003`, and with all its digits when it has more.
 */
[[nodiscard]] QString GetSetNumberText(size_t number);
