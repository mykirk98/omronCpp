#pragma once

#include <optional>
#include <vector>

#include <opencv2/core/types.hpp>

/**
 * @brief The verdict of an inspected image.
 */
enum class Verdict
{
    Ok,
    Ng,
    NotJudged,
    Unreadable
};

/**
 * @brief Why an image could be read but not judged.
 */
enum class NotJudgedReason
{
    NoReference,
    SizeDiffers,
    PartNotFound
};

/**
 * @brief A place where the part differs from good parts by more than the limit.
 */
struct DefectRegion
{
    std::vector<cv::Point2f> outline; ///< Corners of the outline, in pixels of the original image.
    int iArea = 0;                    ///< Area, in pixels of the original image.

    bool operator==(const DefectRegion&) const = default;
};

/**
 * @brief The verdict of one image with what belongs to it. Only NG has defect regions, and only a verdict of not judged has a reason.
 */
class CInspectionResult final
{
public:
    /**
     * @brief Make the result of an image without defects.
     * @param imageSize Size of the original image, in pixels.
     * @return A result without defect regions.
     */
    [[nodiscard]] static CInspectionResult Ok(cv::Size imageSize);

    /**
     * @brief Make the result of an image with defects.
     * @param imageSize Size of the original image, in pixels.
     * @param regions Every defect region of the image, at least one, in any order.
     * @return A result that holds the regions from the largest to the smallest.
     * @throws std::invalid_argument When there is no region.
     */
    [[nodiscard]] static CInspectionResult Ng(cv::Size imageSize, std::vector<DefectRegion> regions);

    /**
     * @brief Make the result of an image that could be read but not judged.
     * @param reason Why the image was not judged.
     * @param imageSize Size of the original image, in pixels.
     * @return A result with the reason.
     */
    [[nodiscard]] static CInspectionResult NotJudged(NotJudgedReason reason, cv::Size imageSize);

    /**
     * @brief Make the result of an image file that could not be read.
     * @return A result without an image size.
     */
    [[nodiscard]] static CInspectionResult Unreadable();

    /**
     * @brief Read the verdict.
     * @return The one verdict of the image.
     */
    [[nodiscard]] Verdict GetVerdict() const noexcept;

    /**
     * @brief Read why the image was not judged.
     * @return The reason, or nothing when the verdict is not `NotJudged`.
     */
    [[nodiscard]] std::optional<NotJudgedReason> GetReason() const noexcept;

    /**
     * @brief Read the defect regions.
     * @return Regions from the largest to the smallest, numbered from 1 in that order; empty unless the verdict is `Ng`.
     */
    [[nodiscard]] const std::vector<DefectRegion>& GetRegions() const noexcept;

    /**
     * @brief Read the size of the original image.
     * @return Size in pixels, or zero by zero when the image could not be read.
     */
    [[nodiscard]] cv::Size GetImageSize() const noexcept;

    bool operator==(const CInspectionResult&) const = default;

private:
    CInspectionResult(Verdict verdict, std::optional<NotJudgedReason> reason, cv::Size imageSize, std::vector<DefectRegion> regions) noexcept;

    Verdict m_verdict;
    std::optional<NotJudgedReason> m_reason;
    cv::Size m_imageSize;
    std::vector<DefectRegion> m_regions;
};
