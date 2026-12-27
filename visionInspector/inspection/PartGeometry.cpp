#include "PartGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

// Lengths are in pixels. The values are those of docs/inspection/inspection-method.md, sections 1, 2 and 6.
static constexpr double SEARCH_SHORT_SIDE = 700.0;
static constexpr double BLUR_SIGMA = 2.0;
static constexpr int CLOSING_DIAMETER = 25;
static constexpr int MINIMUM_AREA = 400;
static constexpr double OUTER_RADIUS_SHARE = 0.99;
static constexpr double HALF_UPRIGHT_SIZE = 350.0;
static constexpr int SPARE_PIXELS = 4;
static constexpr int FIRST_RADIUS = 110;
static constexpr int END_RADIUS = 340;
static constexpr double FULL_TURN = 360.0;
static constexpr int MAXIMUM_SYMMETRY = 12;
static constexpr double SYMMETRY_THRESHOLD = 0.93;
static constexpr int HALF_COVERED = 127;
static constexpr int OUTLINE_POINTS = 720;
static constexpr int MAXIMUM_ROUNDS = 12;
static constexpr double SMALLEST_MOVE = 0.01;
static constexpr double KEPT_SHARE = 0.7;
static constexpr double CLOSE_DISTANCE = 0.5;
// The value of `cv::DIST_L2`. OpenCV 5 declares that name in its geometry module, which this library does not link.
static constexpr int EUCLIDEAN_DISTANCE = 2;
static constexpr double RADIANS_PER_DEGREE = std::numbers::pi / 180.0;
// A position is the middle of a pixel, so the edge of the picture is half a pixel before the first one.
static const cv::Point2d HALF_PIXEL{0.5, 0.5};
static const cv::Point2d UPRIGHT_CENTER{(part::UPRIGHT_SIZE - 1) / 2.0, (part::UPRIGHT_SIZE - 1) / 2.0};

namespace
{
struct Blob
{
    cv::Mat mask; ///< 255 in the blob and 0 elsewhere
    cv::Rect box; ///< Smallest rectangle around the blob
};

struct Misfit
{
    double height = 0.0; ///< How far inside the outline of the part a point lies, in pixels; negative outside
    cv::Vec3d slope;     ///< Change of the height for a move of 1 pixel right and down, and for a turn of 1 radian
};

struct Correction
{
    cv::Point2d move;  ///< In pixels
    double turn = 0.0; ///< In radians
};
} // namespace

static cv::Mat Resize(const cv::Mat& picture, double scale)
{
    cv::Mat resized;
    cv::resize(picture, resized, cv::Size{}, scale, scale, scale < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);
    return resized;
}

static cv::Mat MakeBlurredGray(const cv::Mat& picture)
{
    cv::Mat gray = picture;
    if (picture.channels() != 1)
    {
        cv::cvtColor(picture, gray, cv::COLOR_BGR2GRAY);
    }
    cv::Mat blurred;
    cv::GaussianBlur(gray, blurred, cv::Size{}, BLUR_SIGMA);
    return blurred;
}

static std::optional<Blob> FindLargestBlob(const cv::Mat& blurredGray, int iLevel)
{
    static constexpr int EIGHT_DIRECTIONS = 8;
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int iLabelCount = cv::connectedComponentsWithStats(blurredGray > iLevel, labels, stats, centroids, EIGHT_DIRECTIONS);
    // Label 0 is the background.
    int iLargest = 0;
    for (int iLabel = 1; iLabel < iLabelCount; ++iLabel)
    {
        if (iLargest == 0 || stats.at<int>(iLabel, cv::CC_STAT_AREA) > stats.at<int>(iLargest, cv::CC_STAT_AREA))
        {
            iLargest = iLabel;
        }
    }
    if (iLargest == 0)
    {
        return std::nullopt;
    }
    const cv::Rect box{stats.at<int>(iLargest, cv::CC_STAT_LEFT), stats.at<int>(iLargest, cv::CC_STAT_TOP),
                       stats.at<int>(iLargest, cv::CC_STAT_WIDTH), stats.at<int>(iLargest, cv::CC_STAT_HEIGHT)};
    return Blob{.mask = labels == iLargest, .box = box};
}

static bool TouchesEdge(const Blob& blob) noexcept
{
    return blob.box.x == 0 || blob.box.y == 0 || blob.box.br().x == blob.mask.cols || blob.box.br().y == blob.mask.rows;
}

static cv::Mat Close(const cv::Mat& mask)
{
    static constexpr int REACH = CLOSING_DIAMETER / 2;
    const cv::Mat ellipse = cv::getStructuringElement(cv::MORPH_ELLIPSE, {CLOSING_DIAMETER, CLOSING_DIAMETER});
    // Without background around the mask, a blob close to the edge would be stretched to the edge.
    cv::Mat closed;
    cv::copyMakeBorder(mask, closed, REACH, REACH, REACH, REACH, cv::BORDER_CONSTANT | cv::BORDER_ISOLATED, cv::Scalar{0});
    cv::morphologyEx(closed, closed, cv::MORPH_CLOSE, ellipse);
    return closed(cv::Rect{cv::Point{REACH, REACH}, mask.size()}).clone();
}

static cv::Mat FillHoles(const cv::Mat& mask)
{
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    cv::Mat filled = cv::Mat::zeros(mask.size(), CV_8UC1);
    cv::drawContours(filled, contours, -1, cv::Scalar{255}, cv::FILLED);
    return filled;
}

static cv::Point2d FindCentroid(const cv::Mat& mask)
{
    std::vector<cv::Point> points;
    cv::findNonZero(mask, points);
    const cv::Scalar mean = cv::mean(points);
    return {mean[0], mean[1]};
}

/** @brief Follow the outer edge of a filled shape; the longest one when there are several pieces. */
static std::vector<cv::Point> TraceOutline(const cv::Mat& solid)
{
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(solid, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);
    const auto longest = std::ranges::max_element(contours, {}, &std::vector<cv::Point>::size);
    return longest == contours.end() ? std::vector<cv::Point>{} : *longest;
}

static double MeasureOuterRadius(const part::Shape& shape)
{
    std::vector<double> distances;
    for (const cv::Point& point : TraceOutline(shape.solid))
    {
        distances.push_back(cv::norm(cv::Point2d(point) - shape.center));
    }
    std::ranges::sort(distances);
    // Between two distances, take the value in proportion.
    const double position = OUTER_RADIUS_SHARE * static_cast<double>(distances.size() - 1);
    const size_t below = static_cast<size_t>(position);
    const size_t above = std::min(below + 1, distances.size() - 1);
    return std::lerp(distances[below], distances[above], position - static_cast<double>(below));
}

/** @brief Turn a blob into the shape of a part, or into nothing when it is too small to be one. */
static std::optional<part::Shape> MakeShape(const Blob& blob)
{
    const cv::Mat solid = FillHoles(Close(blob.mask));
    if (cv::countNonZero(solid) < MINIMUM_AREA)
    {
        return std::nullopt;
    }
    return part::Shape{.solid = solid, .open = blob.mask, .center = FindCentroid(solid)};
}

/**
 * @brief Multiply two unwrapped shapes at every turn of the first one and add up the products.
 * @return Sum for each turn, by the number of steps that the first shape is ahead of the second one.
 */
static std::vector<double> Correlate(const cv::Mat& turned, const cv::Mat& fixed)
{
    cv::Mat turnedValues;
    cv::Mat fixedValues;
    turned.convertTo(turnedValues, CV_64F);
    fixed.convertTo(fixedValues, CV_64F);
    // Every row is a circle, so the sums at all turns follow at once from the spectra of the rows.
    cv::dft(turnedValues, turnedValues, cv::DFT_ROWS);
    cv::dft(fixedValues, fixedValues, cv::DFT_ROWS);
    cv::Mat products;
    cv::mulSpectrums(turnedValues, fixedValues, products, cv::DFT_ROWS, true);
    cv::Mat total;
    cv::reduce(products, total, 0, cv::REDUCE_SUM);
    std::vector<double> correlation;
    cv::idft(total, correlation, cv::DFT_ROWS);
    return correlation;
}

/** @brief Pick points at equal distances along a closed line. */
static std::vector<cv::Point2d> SpaceEvenly(const std::vector<cv::Point>& line, int iCount)
{
    // How far along the line each of its points is; the last entry is the first point again.
    std::vector<double> distances{0.0};
    for (size_t index = 0; index < line.size(); ++index)
    {
        distances.push_back(distances.back() + cv::norm(line[(index + 1) % line.size()] - line[index]));
    }
    std::vector<cv::Point2d> points;
    size_t segment = 0;
    // A line without a length, such as one of a single point, has no outline to follow.
    for (int iPoint = 0; iPoint < iCount && distances.back() > 0.0; ++iPoint)
    {
        const double distance = distances.back() * iPoint / iCount;
        while (distances[segment + 1] <= distance)
        {
            ++segment;
        }
        const cv::Point2d start = line[segment];
        const cv::Point2d end = line[(segment + 1) % line.size()];
        points.push_back(start + (end - start) * ((distance - distances[segment]) / (distances[segment + 1] - distances[segment])));
    }
    return points;
}

/** @brief Measure at every pixel how far inside the outline of a shape it is; negative outside, 0 on the outline. */
static cv::Mat MeasureHeights(const cv::Mat& solid)
{
    cv::Mat inside;
    cv::Mat outside;
    cv::distanceTransform(solid, inside, EUCLIDEAN_DISTANCE, cv::DIST_MASK_PRECISE);
    cv::distanceTransform(~solid, outside, EUCLIDEAN_DISTANCE, cv::DIST_MASK_PRECISE);
    cv::Mat heights = inside - outside;
    // The outline runs through the outermost pixels of the shape, which are 1 away from the nearest pixel outside.
    cv::subtract(heights, 1.0, heights, solid);
    return heights;
}

/** @brief Read a value between the pixels of a map (`CV_32FC1`), or at its edge for a position outside it. */
static double ReadBetween(const cv::Mat& map, cv::Point2d position)
{
    const double x = std::clamp(position.x, 0.0, map.cols - 1.0);
    const double y = std::clamp(position.y, 0.0, map.rows - 1.0);
    const int iLeft = std::min(static_cast<int>(x), map.cols - 2);
    const int iTop = std::min(static_cast<int>(y), map.rows - 2);
    const double top = std::lerp(map.at<float>(iTop, iLeft), map.at<float>(iTop, iLeft + 1), x - iLeft);
    const double bottom = std::lerp(map.at<float>(iTop + 1, iLeft), map.at<float>(iTop + 1, iLeft + 1), x - iLeft);
    return std::lerp(top, bottom, y - iTop);
}

/** @brief Turn a point of the reference, given from its center, and move it to where a pose puts it. */
static cv::Point2d Place(const part::Pose& pose, cv::Point2d point) noexcept
{
    const double cosine = std::cos(pose.angle * RADIANS_PER_DEGREE);
    const double sine = std::sin(pose.angle * RADIANS_PER_DEGREE);
    return pose.center + cv::Point2d{cosine * point.x - sine * point.y, sine * point.x + cosine * point.y};
}

static cv::Point2d FindMiddle(cv::Size size) noexcept
{
    return {(size.width - 1) / 2.0, (size.height - 1) / 2.0};
}

/** @brief Draw a picture of another size whose middle is the center of a pose, and in which the pose is straight. */
static cv::Mat Turn(const cv::Mat& picture, cv::Size size, const part::Pose& pose, int iBorderMode)
{
    const cv::Point2d origin = Place(pose, -FindMiddle(size));
    const cv::Point2d right = Place({.angle = pose.angle}, {1.0, 0.0});
    const cv::Point2d down = Place({.angle = pose.angle}, {0.0, 1.0});
    const cv::Matx23d toPicture{right.x, down.x, origin.x, right.y, down.y, origin.y};
    cv::Mat turned;
    cv::warpAffine(picture, turned, toPicture, size, cv::INTER_LINEAR | cv::WARP_INVERSE_MAP, iBorderMode);
    return turned;
}

/** @brief Measure for every point of the reference outline how far it is from the outline of the part. */
static std::vector<Misfit> MeasureMisfits(const cv::Mat& heights, const part::Pose& pose, const std::vector<cv::Point2d>& referenceOutline)
{
    std::vector<Misfit> misfits;
    misfits.reserve(referenceOutline.size());
    for (const cv::Point2d& point : referenceOutline)
    {
        const cv::Point2d position = Place(pose, point);
        const cv::Point2d arm = position - pose.center;
        const double slopeX = (ReadBetween(heights, position + cv::Point2d{1.0, 0.0}) - ReadBetween(heights, position - cv::Point2d{1.0, 0.0})) / 2.0;
        const double slopeY = (ReadBetween(heights, position + cv::Point2d{0.0, 1.0}) - ReadBetween(heights, position - cv::Point2d{0.0, 1.0})) / 2.0;
        misfits.push_back({.height = ReadBetween(heights, position), .slope = {slopeX, slopeY, slopeY * arm.x - slopeX * arm.y}});
    }
    return misfits;
}

/** @brief Find the misfit that a point may have and still count: the worst points are left out unless they are close. */
static double FindLimit(const std::vector<Misfit>& misfits)
{
    std::vector<double> distances;
    distances.reserve(misfits.size());
    for (const Misfit& misfit : misfits)
    {
        distances.push_back(std::abs(misfit.height));
    }
    std::ranges::sort(distances);
    const size_t keptCount = static_cast<size_t>(std::lround(KEPT_SHARE * static_cast<double>(distances.size())));
    return keptCount == 0 ? CLOSE_DISTANCE : std::max(distances[keptCount - 1], CLOSE_DISTANCE);
}

/** @brief Find the move and the turn that bring the points onto the outline, by least squares; none when they do not tell. */
static Correction FindCorrection(const std::vector<Misfit>& misfits)
{
    const double limit = FindLimit(misfits);
    cv::Matx33d products = cv::Matx33d::zeros();
    cv::Vec3d target;
    for (const Misfit& misfit : misfits)
    {
        if (std::abs(misfit.height) <= limit)
        {
            products += misfit.slope * misfit.slope.t();
            target -= misfit.slope * misfit.height;
        }
    }
    cv::Vec3d solution;
    if (!cv::solve(products, target, solution, cv::DECOMP_CHOLESKY))
    {
        return Correction{};
    }
    return Correction{.move = {solution[0], solution[1]}, .turn = solution[2]};
}

part::SearchPicture part::MakeSearchPicture(const cv::Mat& image)
{
    const double scale = SEARCH_SHORT_SIDE / std::min(image.cols, image.rows);
    return SearchPicture{.pixels = MakeBlurredGray(Resize(image, scale)), .scale = scale};
}

std::optional<part::Location> part::Locate(const SearchPicture& picture, int iLevel)
{
    const std::optional<Blob> blob = FindLargestBlob(picture.pixels, iLevel);
    if (!blob.has_value() || TouchesEdge(*blob))
    {
        return std::nullopt;
    }
    const std::optional<Shape> shape = MakeShape(*blob);
    if (!shape.has_value())
    {
        return std::nullopt;
    }
    return Location{.center = (shape->center + HALF_PIXEL) / picture.scale - HALF_PIXEL,
                    .outerRadius = MeasureOuterRadius(*shape) / picture.scale};
}

part::WorkingPicture part::MakeWorkingPicture(const cv::Mat& image, cv::Point2d center, double scale)
{
    const int iReach = cvCeil(HALF_UPRIGHT_SIZE / scale) + SPARE_PIXELS;
    const cv::Rect wanted{cvRound(center.x) - iReach, cvRound(center.y) - iReach, 2 * iReach + 1, 2 * iReach + 1};
    const cv::Rect available = wanted & cv::Rect{cv::Point{}, image.size()};
    const cv::Point before = available.tl() - wanted.tl();
    const cv::Point after = wanted.br() - available.br();
    cv::Mat surroundings;
    cv::copyMakeBorder(image(available), surroundings, before.y, after.y, before.x, after.x, cv::BORDER_REPLICATE | cv::BORDER_ISOLATED);
    return WorkingPicture{.pixels = Resize(surroundings, scale), .origin = wanted.tl(), .scale = scale};
}

std::optional<part::Shape> part::FindShape(const WorkingPicture& picture, int iLevel)
{
    const std::optional<Blob> blob = FindLargestBlob(MakeBlurredGray(picture.pixels), iLevel);
    return blob.has_value() ? MakeShape(*blob) : std::nullopt;
}

cv::Mat part::Unwrap(const cv::Mat& solid, cv::Point2d center)
{
    cv::Mat polar;
    // Without the fill, what lies outside the picture would be left uninitialized.
    cv::warpPolar(solid, polar, {END_RADIUS, ANGLE_STEPS}, center, END_RADIUS, cv::INTER_LINEAR | cv::WARP_FILL_OUTLIERS);
    cv::Mat unwrapped;
    cv::transpose(polar.colRange(FIRST_RADIUS, END_RADIUS), unwrapped);
    return unwrapped;
}

double part::FindAngle(const cv::Mat& unwrapped, const cv::Mat& unwrappedReference)
{
    const std::vector<double> correlation = Correlate(unwrapped, unwrappedReference);
    const int iBest = static_cast<int>(std::ranges::max_element(correlation) - correlation.begin());
    const double before = correlation[(iBest + ANGLE_STEPS - 1) % ANGLE_STEPS];
    const double after = correlation[(iBest + 1) % ANGLE_STEPS];
    // The highest point of the parabola through the three values. A flat top has none.
    const double curvature = before - 2.0 * correlation[iBest] + after;
    const double offset = curvature < 0.0 ? 0.5 * (before - after) / curvature : 0.0;
    const double angle = (iBest + offset) * FULL_TURN / ANGLE_STEPS;
    return angle < 0.0 ? angle + FULL_TURN : angle;
}

int part::CountSymmetry(const cv::Mat& unwrapped)
{
    cv::Mat values;
    unwrapped.convertTo(values, CV_64F);
    values -= cv::mean(values);
    const std::vector<double> correlation = Correlate(values, values);
    for (int iCount = MAXIMUM_SYMMETRY; iCount > 1; --iCount)
    {
        bool bLooksTheSame = true;
        for (int iTurn = 1; iTurn < iCount; ++iTurn)
        {
            const int iStep = cvRound(static_cast<double>(iTurn) * ANGLE_STEPS / iCount);
            bLooksTheSame = bLooksTheSame && correlation[iStep] > SYMMETRY_THRESHOLD * correlation[0];
        }
        if (bLooksTheSame)
        {
            return iCount;
        }
    }
    return 1;
}

part::CReferenceShape::CReferenceShape(cv::Mat solid, cv::Mat unwrapped, std::vector<cv::Point2d> outline) noexcept
    : m_solid{std::move(solid)},
      m_unwrapped{std::move(unwrapped)},
      m_outline{std::move(outline)}
{
}

part::CReferenceShape part::CReferenceShape::Create(const cv::Mat& solid)
{
    static constexpr int MAP_LENGTH = UPRIGHT_SIZE / 2;
    if (solid.size() != cv::Size{MAP_LENGTH, MAP_LENGTH} || solid.type() != CV_8UC1)
    {
        throw std::invalid_argument{"The map of the filled shape must have 8 bits, 1 channel and half the size of the upright picture."};
    }
    const cv::Mat upright = Resize(solid, static_cast<double>(UPRIGHT_SIZE) / solid.cols);
    std::vector<cv::Point2d> outline = SpaceEvenly(TraceOutline(upright > HALF_COVERED), OUTLINE_POINTS);
    for (cv::Point2d& point : outline)
    {
        point -= UPRIGHT_CENTER;
    }
    // A copy, so that the three stay in step when the caller changes the map.
    return CReferenceShape{solid.clone(), Unwrap(upright, UPRIGHT_CENTER), std::move(outline)};
}

const cv::Mat& part::CReferenceShape::GetSolid() const noexcept
{
    return m_solid;
}

const cv::Mat& part::CReferenceShape::GetUnwrapped() const noexcept
{
    return m_unwrapped;
}

const std::vector<cv::Point2d>& part::CReferenceShape::GetOutline() const noexcept
{
    return m_outline;
}

part::Pose part::Refine(const Pose& start, const cv::Mat& solid, const std::vector<cv::Point2d>& referenceOutline)
{
    const cv::Mat heights = MeasureHeights(solid);
    Pose pose = start;
    for (int iRound = 0; iRound < MAXIMUM_ROUNDS; ++iRound)
    {
        const Correction correction = FindCorrection(MeasureMisfits(heights, pose, referenceOutline));
        pose.center += correction.move;
        pose.angle += correction.turn / RADIANS_PER_DEGREE;
        if (cv::norm(correction.move) < SMALLEST_MOVE)
        {
            break;
        }
    }
    return pose;
}

cv::Mat part::MakeUpright(const cv::Mat& picture, const Pose& pose)
{
    return Turn(picture, {UPRIGHT_SIZE, UPRIGHT_SIZE}, pose, cv::BORDER_REPLICATE);
}

cv::Mat part::MakeUprightMap(const cv::Mat& mask, const Pose& pose)
{
    // Outside the working picture there is no part.
    return Resize(Turn(mask, {UPRIGHT_SIZE, UPRIGHT_SIZE}, pose, cv::BORDER_CONSTANT), 0.5);
}

double part::MeasureOverlap(const cv::Mat& solid, const cv::Mat& referenceSolid)
{
    const cv::Mat covered = solid > HALF_COVERED;
    const cv::Mat referenceCovered = referenceSolid > HALF_COVERED;
    const int iEither = cv::countNonZero(covered | referenceCovered);
    return iEither == 0 ? 0.0 : static_cast<double>(cv::countNonZero(covered & referenceCovered)) / iEither;
}

std::vector<cv::Mat> part::RotateBySymmetry(const cv::Mat& map, int iSymmetry)
{
    std::vector<cv::Mat> maps{map};
    for (int iTurn = 1; iTurn < iSymmetry; ++iTurn)
    {
        const Pose pose{.center = FindMiddle(map.size()), .angle = iTurn * FULL_TURN / iSymmetry};
        maps.push_back(Turn(map, map.size(), pose, cv::BORDER_REPLICATE));
    }
    return maps;
}

std::optional<part::Alignment> part::Align(const cv::Mat& image, int iLevel, double scale, const CReferenceShape& reference)
{
    const std::optional<Location> location = Locate(MakeSearchPicture(image), iLevel);
    if (!location.has_value())
    {
        return std::nullopt;
    }
    const WorkingPicture picture = MakeWorkingPicture(image, location->center, scale);
    const std::optional<Shape> shape = FindShape(picture, iLevel);
    if (!shape.has_value())
    {
        return std::nullopt;
    }
    const Pose rough{.center = shape->center, .angle = FindAngle(Unwrap(shape->solid, shape->center), reference.GetUnwrapped())};
    const Pose pose = Refine(rough, shape->solid, reference.GetOutline());
    if (MeasureOverlap(MakeUprightMap(shape->solid, pose), reference.GetSolid()) < MINIMUM_OVERLAP)
    {
        return std::nullopt;
    }
    return Alignment{.picture = picture, .pose = pose};
}

cv::Point2d part::FindImagePosition(const Alignment& alignment, cv::Point2d position) noexcept
{
    const cv::Point2d inPicture = Place(alignment.pose, position - UPRIGHT_CENTER);
    return (inPicture + HALF_PIXEL) / alignment.picture.scale - HALF_PIXEL + cv::Point2d(alignment.picture.origin);
}
