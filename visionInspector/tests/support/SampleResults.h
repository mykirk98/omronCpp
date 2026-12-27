#pragma once

#include <cstddef>

#include <opencv2/core/types.hpp>

#include "InspectionResult.h"

/** @brief Size of the images that the results below belong to. */
inline const cv::Size IMAGE_SIZE{700, 700};

/** @brief A defect region for tests that do not depend on where it is. */
inline const DefectRegion REGION{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12};

// One result of every kind.
inline const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
inline const CInspectionResult NG = CInspectionResult::Ng(IMAGE_SIZE, {REGION});
inline const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
inline const CInspectionResult SIZE_DIFFERS = CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE);
inline const CInspectionResult PART_NOT_FOUND = CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE);
inline const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

/**
 * @brief Give every image of a list a size of its own, so that a result shows which image it belongs to.
 * @param index Position of the image in the list.
 * @return Size of the image, in pixels.
 */
[[nodiscard]] cv::Size GetSize(size_t index);

/**
 * @brief Make the result of an image with the size from `GetSize` that was inspected without a reference.
 * @param index Position of the image in the list.
 * @return A result with the size of that image.
 */
[[nodiscard]] CInspectionResult WithoutReference(size_t index);

/**
 * @brief Make the result of an image with the size from `GetSize` that was inspected with a reference for another size.
 * @param index Position of the image in the list.
 * @return A result with the size of that image.
 */
[[nodiscard]] CInspectionResult WithOtherSize(size_t index);
