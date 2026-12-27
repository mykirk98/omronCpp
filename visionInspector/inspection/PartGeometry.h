#pragma once

#include <optional>
#include <vector>

#include <opencv2/core.hpp>

/**
 * Finds the part in an image and lines it up with the reference. Images have 8 bits and 1 channel, or 3 channels
 * in the order blue, green, red. In every position a whole number is the middle of a pixel, and angles are clockwise.
 * The functions keep nothing between calls, so several threads may call them at once.
 */
namespace part
{
/** @brief Width and height of the upright picture, in which the part is straight and in the middle, in pixels. */
constexpr int UPRIGHT_SIZE = 700;

/** @brief Steps that an unwrapped shape divides the full turn into. */
constexpr int ANGLE_STEPS = 1440;

/** @brief Least overlap with the reference that a part has. */
constexpr double MINIMUM_OVERLAP = 0.87;

/** @brief Outer radius that the scale of the reference gives the part, in pixels of the working picture. */
constexpr double OUTER_RADIUS = 305.0;

/** @brief Highest rotational symmetry that is recognized. */
constexpr int MAXIMUM_SYMMETRY = 12;

/**
 * @brief The whole image as a small, blurred gray picture, in which the part is looked for first.
 */
struct SearchPicture
{
    cv::Mat pixels;     ///< Gray picture (`CV_8UC1`)
    double scale = 1.0; ///< Size of the picture as a multiple of the size of the image
};

/**
 * @brief Where a part lies in an image, before it is measured more closely.
 */
struct Location
{
    cv::Point2d center;       ///< Center of the part, in pixels of the image
    double outerRadius = 0.0; ///< Distance from the center that 99% of the outline is within, in pixels of the image
};

/**
 * @brief The surroundings of the part, cut out of the image at the size that the reference has.
 */
struct WorkingPicture
{
    cv::Mat pixels;     ///< Picture in the colors of the image
    cv::Point origin;   ///< Pixel of the image at the upper left of the picture; it may be outside the image
    double scale = 1.0; ///< Size of the picture as a multiple of the size of the image
};

/**
 * @brief The shape of a part in its working picture. Both masks are 255 on the part and 0 elsewhere (`CV_8UC1`).
 */
struct Shape
{
    cv::Mat solid;      ///< Part with its gaps closed and its holes filled
    cv::Mat open;       ///< Part as it is brighter than the level: without its holes and without dark lines
    cv::Point2d center; ///< Center of `solid`
};

/**
 * @brief How a part lies in its working picture.
 */
struct Pose
{
    cv::Point2d center; ///< Where the center of the reference is, in pixels of the working picture
    double angle = 0.0; ///< Turn from the reference, in degrees
};

/**
 * @brief The filled shape that parts are lined up with.
 */
class CReferenceShape final
{
public:
    /**
     * @brief Prepare the filled shape of the reference for lining up parts with it.
     * @param solid Map of the filled shape (`CV_8UC1`), half the size of the upright picture.
     * @return Shape with what is calculated from the map.
     * @throws std::invalid_argument The size or the format of the map is another one.
     */
    [[nodiscard]] static CReferenceShape Create(const cv::Mat& solid);

    /**
     * @brief Read the map of the filled shape.
     * @return Map that is 255 where every normal image has the part (`CV_8UC1`).
     */
    [[nodiscard]] const cv::Mat& GetSolid() const noexcept;

    /**
     * @brief Read the shape unrolled around the center of the upright picture.
     * @return Unwrapped shape, as `Unwrap` gives it.
     */
    [[nodiscard]] const cv::Mat& GetUnwrapped() const noexcept;

    /**
     * @brief Read evenly spaced points of the outline.
     * @return Points in pixels from the center of the upright picture; none when no cell of the map is above half.
     */
    [[nodiscard]] const std::vector<cv::Point2d>& GetOutline() const noexcept;

private:
    CReferenceShape(cv::Mat solid, cv::Mat unwrapped, std::vector<cv::Point2d> outline) noexcept;

    cv::Mat m_solid;
    cv::Mat m_unwrapped;
    std::vector<cv::Point2d> m_outline;
};

/**
 * @brief A part that was found in an image and lined up with the reference.
 */
struct Alignment
{
    WorkingPicture picture; ///< Surroundings of the part
    Pose pose;              ///< How the part lies in `picture`
};

/**
 * @brief Shrink or enlarge an image to the picture in which the part is looked for.
 * @param image Image of any size.
 * @return Picture of the whole image.
 */
[[nodiscard]] SearchPicture MakeSearchPicture(const cv::Mat& image);

/**
 * @brief Find where the part lies in an image.
 * @param picture Picture of the whole image.
 * @param iLevel Gray level from 0 to 255 that divides the part from the darker background.
 * @return Place of the part, or nothing when the image shows no part or only a piece of one.
 */
[[nodiscard]] std::optional<Location> Locate(const SearchPicture& picture, int iLevel);

/**
 * @brief Cut the surroundings of the part out of the image.
 * @param image Image that the part was found in.
 * @param center Center of the part, in pixels of the image.
 * @param scale Scale of the reference, which makes the outer radius of the part `OUTER_RADIUS`.
 * @return Picture with the center of the part in its middle; what lies outside the image repeats the edge of the image.
 */
[[nodiscard]] WorkingPicture MakeWorkingPicture(const cv::Mat& image, cv::Point2d center, double scale);

/**
 * @brief Find the shape of the part in its working picture.
 * @param picture Working picture.
 * @param iLevel Gray level from 0 to 255 that divides the part from the darker background.
 * @return Shape of the part, or nothing when the picture shows no part.
 */
[[nodiscard]] std::optional<Shape> FindShape(const WorkingPicture& picture, int iLevel);

/**
 * @brief Unroll the outer part of a shape around its center, so that turning the shape shifts the columns.
 * @param solid Shape with its holes filled, at the size of the working picture or the upright picture.
 * @param center Center to unroll it around, in pixels of `solid`.
 * @return Unwrapped shape in the format of `solid`: a row for every pixel of the radius, a column for each of `ANGLE_STEPS`.
 */
[[nodiscard]] cv::Mat Unwrap(const cv::Mat& solid, cv::Point2d center);

/**
 * @brief Find how far a shape is turned from the reference.
 * @param unwrapped Unwrapped shape.
 * @param unwrappedReference Unwrapped reference, whose format may differ (`CV_8UC1`, `CV_32FC1` or `CV_64FC1`).
 * @return Turn in degrees, from 0 to 360, finer than one of `ANGLE_STEPS`.
 */
[[nodiscard]] double FindAngle(const cv::Mat& unwrapped, const cv::Mat& unwrappedReference);

/**
 * @brief Count in how many positions of a full turn a shape looks the same.
 * @param unwrapped Unwrapped shape.
 * @return Rotational symmetry from 1 to `MAXIMUM_SYMMETRY`; 1 when only the full turn looks the same.
 */
[[nodiscard]] int CountSymmetry(const cv::Mat& unwrapped);

/**
 * @brief Move and turn a pose until the outline of the reference lies on the outline of the part.
 * @param start Pose that is a few pixels and degrees off at most.
 * @param solid Shape of the part with its holes filled, in its working picture.
 * @param referenceOutline Outline of a `CReferenceShape`.
 * @return Pose that fits most of the outline; a part of it that is bent does not count.
 */
[[nodiscard]] Pose Refine(const Pose& start, const cv::Mat& solid, const std::vector<cv::Point2d>& referenceOutline);

/**
 * @brief Turn a working picture so that the part lies as the reference does.
 * @param picture Pixels of the working picture.
 * @param pose How the part lies in `picture`.
 * @return Picture of `UPRIGHT_SIZE` in the format of `picture`; what lies outside `picture` repeats its edge.
 */
[[nodiscard]] cv::Mat MakeUpright(const cv::Mat& picture, const Pose& pose);

/**
 * @brief Turn a mask of the part so that it lies as the reference does, and shrink it to a map.
 * @param mask One of the masks of a `Shape`.
 * @param pose How the part lies in the working picture.
 * @return Map half the size of the upright picture (`CV_8UC1`): how much of each cell the mask covers, 255 for all of it.
 */
[[nodiscard]] cv::Mat MakeUprightMap(const cv::Mat& mask, const Pose& pose);

/**
 * @brief Measure how well a part covers the reference.
 * @param solid Map of the filled shape of the part, from `MakeUprightMap`.
 * @param referenceSolid Map of the filled shape of the reference.
 * @return Cells that are more than half covered in both maps, as a share of those in either; 0 when there are none.
 */
[[nodiscard]] double MeasureOverlap(const cv::Mat& solid, const cv::Mat& referenceSolid);

/**
 * @brief Turn a map to every position in which the part looks the same.
 * @param map Map of any format, such as the values of an image or a shape.
 * @param iSymmetry Rotational symmetry from 1 to `MAXIMUM_SYMMETRY`.
 * @return As many maps as the symmetry; the first one is `map` itself.
 */
[[nodiscard]] std::vector<cv::Mat> RotateBySymmetry(const cv::Mat& map, int iSymmetry);

/**
 * @brief Find the part in an image and line it up with the reference.
 * @param image Image to inspect.
 * @param iLevel Gray level of the reference, from 0 to 255.
 * @param scale Scale of the reference.
 * @param reference Shape of the reference.
 * @return Part with its pose, or nothing when the image shows no part, only a piece of one, or another object.
 */
[[nodiscard]] std::optional<Alignment> Align(const cv::Mat& image, int iLevel, double scale, const CReferenceShape& reference);

/**
 * @brief Find where a position of the upright picture is in the image.
 * @param alignment Part that the upright picture was made from.
 * @param position Position in the upright picture, in pixels.
 * @return Position in the image, in pixels.
 */
[[nodiscard]] cv::Point2d FindImagePosition(const Alignment& alignment, cv::Point2d position) noexcept;
} // namespace part
