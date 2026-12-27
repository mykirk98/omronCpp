#pragma once

#include <vector>

#include "NutImage.h"
#include "Reference.h"

/**
 * @brief Describe a normal nut in the middle of an image that `MakeNutReference` fits.
 * @param iMagnification Width and height of the image as a multiple of the usual ones; the nut grows with them.
 * @return Settings that a test can change before it draws the image.
 */
[[nodiscard]] NutImage DescribeNut(int iMagnification = 1);

/**
 * @brief Describe a normal nut of the other shape that `MakeNutReference` knows.
 * @return Settings that a test can change before it draws the image.
 */
[[nodiscard]] NutImage DescribeNutOfOtherShape();

/**
 * @brief Describe just enough normal nuts for a reference, each with a place, an angle and a noise of its own.
 * @param iMagnification The same as for `DescribeNut`.
 * @return Settings with more noise than those from `DescribeNut`, so that a nut from there clearly fits the reference.
 */
[[nodiscard]] std::vector<NutImage> DescribeNormalNuts(int iMagnification = 1);

/**
 * @brief Make a reference from as few images of synthetic nuts as possible, one of them a normal nut of another shape.
 * @param iMagnification The same as for `DescribeNut`.
 * @return Reference that a nut from `DescribeNut` clearly fits, because the images it is made from have more noise.
 */
[[nodiscard]] CReference MakeNutReference(int iMagnification = 1);
