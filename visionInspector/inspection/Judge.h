#pragma once

#include <optional>

#include <opencv2/core.hpp>

#include "InspectionResult.h"
#include "Sensitivity.h"

class CReference;

/**
 * @brief The verdict of an image and where its defects are.
 */
namespace inspection
{
/**
 * @brief Judge one image, also when several threads do so at once with the same reference.
 * @param image Image of 8 bits with 1 channel or 3 channels in the order blue, green, red; nothing when it could not be read.
 * @param pReference Reference to judge the image by, or `nullptr` when there is none.
 * @param sensitivity How strictly to judge.
 * @return Verdict, with the reason or the defect regions that belong to it.
 */
[[nodiscard]] CInspectionResult Judge(const std::optional<cv::Mat>& image, const CReference* pReference, CSensitivity sensitivity);
} // namespace inspection
