#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <stop_token>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "LocalTime.h"
#include "PartGeometry.h"
#include "Reference.h"

/**
 * @brief Why no reference was made.
 */
enum class ReferenceBuildError
{
    TooFewImages,
    Cancelled
};

/**
 * @brief Why no reference was made, with what a person needs to know about it.
 */
struct ReferenceBuildFailure
{
    ReferenceBuildError error = ReferenceBuildError::Cancelled; ///< What went wrong
    size_t usableCount = 0;                                     ///< Images that could be used, when there were too few
};

/**
 * @brief The calculation of a reference from normal images that the caller reads twice. Call `Survey` for every image, `FindParts` once, `Add` for every image that is left, and `Finish` once.
 */
class CReferenceBuilder final
{
public:
    /** @brief Fewest usable images that a reference is made from. */
    static constexpr size_t MINIMUM_IMAGES = CReference::MINIMUM_IMAGE_COUNT;

    /**
     * @brief Take an image in the first reading.
     * @param index Number that the caller knows the image by, another one for each image.
     * @param image Normal image of 8 bits with 1 channel, or 3 channels in the order blue, green, red.
     * @return Whether the image was taken; it is not when its size differs from the images before it.
     */
    [[nodiscard]] bool Survey(size_t index, const cv::Mat& image);

    /**
     * @brief Find out which images show a whole part, between the two readings.
     * @param stopToken Tells when to give up, which takes less than a second.
     * @return Numbers of the images to read again, in ascending order and possibly none, or the failure `Cancelled`.
     */
    [[nodiscard]] std::expected<std::vector<size_t>, ReferenceBuildFailure> FindParts(std::stop_token stopToken);

    /**
     * @brief Take an image in the second reading.
     * @param index One of the numbers from `FindParts`; an image that is not added is left out.
     * @param image The same image as in the first reading.
     * @throws std::invalid_argument `FindParts` did not give the number, or the image has another size than in the first reading.
     */
    void Add(size_t index, const cv::Mat& image);

    /**
     * @brief Make the reference from the added images.
     * @param sName Name that a person gave the reference, not empty.
     * @param createdAt When the reference is made.
     * @param stopToken Tells when to give up, which takes less than a second.
     * @return The reference, or why there is none.
     * @throws std::invalid_argument The name is empty or no clock shows the time.
     */
    [[nodiscard]] std::expected<CReference, ReferenceBuildFailure> Finish(const std::string& sName, const LocalTime& createdAt, std::stop_token stopToken);

private:
    struct CutOut
    {
        cv::Mat pixels;    ///< Working picture
        part::Shape shape; ///< Shape of the part in the working picture
    };

    cv::Size m_imageSize;
    std::array<std::int64_t, 256> m_histogram{};
    std::map<size_t, part::SearchPicture> m_searchPictures;
    std::map<size_t, cv::Point2d> m_centers;
    int m_iLevel = 0;
    double m_scale = 0.0;
    std::map<size_t, CutOut> m_cutOuts;
};
