#include "ReferenceBuilder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "Comparison.h"
#include "LocalTime.h"
#include "PartGeometry.h"
#include "Reference.h"

// The values are those of docs/inspection/inspection-method.md, section 6.
static constexpr int AVERAGING_ROUNDS = 3;
static constexpr int GROUP_COUNT = 5;
static constexpr double LIMIT_DEVIATIONS = 2.05;
static constexpr double LEAST_SCORE = 0.001;
static constexpr double OTHER_SHAPE_DEVIATIONS = 6.0;
// Turns the median absolute deviation of normally distributed numbers into their standard deviation.
static constexpr double DEVIATIONS_PER_MEDIAN = 1.4826;
static constexpr int HIGHEST_SYMMETRY = 12;
static constexpr double FULL_TURN = 360.0;

static constexpr std::unexpected CANCELLED{ReferenceBuildFailure{.error = ReferenceBuildError::Cancelled}};

namespace
{
/** @brief The part of a normal image while it is lined up with the others. */
struct Sample
{
    cv::Mat pixels;    ///< Working picture
    part::Shape shape; ///< Shape in the working picture
    cv::Mat unwrapped; ///< Filled shape, unrolled around its center
    part::Pose pose;   ///< How the part lies in the working picture
};

/** @brief Averages of the masks of all parts (`CV_8UC1`), 255 where every image has the part. */
struct Masks
{
    cv::Mat solid; ///< Filled shape
    cv::Mat open;  ///< Shape without its holes
};

/** @brief A normal image, as it is compared with the others. */
struct NormalImage
{
    cv::Mat values;   ///< Values to compare, without the tint of the image
    size_t group = 0; ///< Group that the image is left out with
};

/** @brief What the mean and the spread of some images follow from. */
struct Sums
{
    cv::Mat values = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_64FC3);  ///< Sum of the values
    cv::Mat squares = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_64FC3); ///< Sum of their squares
    int iCount = 0;                                                 ///< Maps that were added
};

using GroupSums = std::array<Sums, GROUP_COUNT>;

struct Statistics
{
    cv::Mat mean;   ///< Mean of the values (`CV_32FC3`)
    cv::Mat spread; ///< Their standard deviation (`CV_32FC3`)
};

/** @brief What normal images look like, and how much each of them differs from the others. */
struct Norm
{
    Statistics statistics;            ///< Mean and spread of all the images
    std::vector<cv::Vec3d> logScores; ///< Logarithm of the score of each image by each rule, compared with the other groups
};

/** @brief What images are compared with. */
struct NormalValues
{
    Statistics statistics;            ///< Mean and spread of the images without the other shapes
    std::array<double, 3> limits{};   ///< Greatest normal score by each rule
    std::vector<cv::Mat> otherShapes; ///< Lightness of the images whose shape is another one
};
} // namespace

/**
 * @brief Do the same work for one item after the other, until asked to stop.
 * @return Whether the work was done for every item.
 */
template <typename Items, typename Work>
[[nodiscard]] static bool DoForEach(Items& items, const std::stop_token& stopToken, const Work& work)
{
    for (auto& item : items)
    {
        if (stopToken.stop_requested())
        {
            return false;
        }
        work(item);
    }
    return true;
}

/** @brief Find the median of at least one number. */
static double FindMedian(std::vector<double> numbers)
{
    std::ranges::sort(numbers);
    return (numbers[(numbers.size() - 1) / 2] + numbers[numbers.size() / 2]) / 2.0;
}

/** @brief Find the gray level that divides the pixels best into dark and bright ones, by Otsu's method. */
static int FindLevel(const std::array<std::int64_t, 256>& histogram)
{
    double count = 0.0;
    double sum = 0.0;
    for (size_t gray = 0; gray < histogram.size(); ++gray)
    {
        count += static_cast<double>(histogram[gray]);
        sum += static_cast<double>(histogram[gray]) * static_cast<double>(gray);
    }
    size_t level = 0;
    double greatestContrast = 0.0;
    double darkCount = 0.0;
    double darkSum = 0.0;
    for (size_t gray = 0; gray < histogram.size(); ++gray)
    {
        darkCount += static_cast<double>(histogram[gray]);
        darkSum += static_cast<double>(histogram[gray]) * static_cast<double>(gray);
        const double brightCount = count - darkCount;
        if (darkCount == 0.0 || brightCount == 0.0)
        {
            continue;
        }
        const double difference = (sum - darkSum) / brightCount - darkSum / darkCount;
        const double contrast = darkCount * brightCount * difference * difference;
        if (contrast > greatestContrast)
        {
            greatestContrast = contrast;
            level = gray;
        }
    }
    return static_cast<int>(level);
}

/** @brief Unwrap every part that was cut out, in the order of the images. */
template <typename CutOuts>
static std::optional<std::vector<Sample>> MakeSamples(const CutOuts& cutOuts, const std::stop_token& stopToken)
{
    std::vector<Sample> samples;
    const bool bDone = DoForEach(cutOuts, stopToken, [&](const auto& entry) {
        const auto& [pixels, shape] = entry.second;
        samples.push_back({.pixels = pixels, .shape = shape, .unwrapped = part::Unwrap(shape.solid, shape.center)});
    });
    return bDone ? std::optional{std::move(samples)} : std::nullopt;
}

/** @brief Find the symmetry that most parts have; the smallest one when several are as frequent. */
static std::optional<int> FindCommonSymmetry(const std::vector<Sample>& samples, const std::stop_token& stopToken)
{
    std::array<int, HIGHEST_SYMMETRY + 1> counts{};
    if (!DoForEach(samples, stopToken, [&](const Sample& sample) { ++counts.at(static_cast<size_t>(part::CountSymmetry(sample.unwrapped))); }))
    {
        return std::nullopt;
    }
    return static_cast<int>(std::ranges::max_element(counts) - counts.begin());
}

/** @brief Turn an unwrapped shape back by a number of steps from 0 to below `part::ANGLE_STEPS`. */
static cv::Mat TurnBack(const cv::Mat& unwrapped, int iSteps)
{
    cv::Mat twoTurns;
    cv::hconcat(unwrapped, unwrapped, twoTurns);
    return twoTurns.colRange(iSteps, iSteps + unwrapped.cols);
}

/** @brief Pick the part whose size is the most usual one. */
static const Sample& PickStart(const std::vector<Sample>& samples)
{
    std::vector<double> areas;
    for (const Sample& sample : samples)
    {
        areas.push_back(cv::countNonZero(sample.shape.solid));
    }
    const double median = FindMedian(areas);
    const auto closest = std::ranges::min_element(areas, {}, [median](double area) { return std::abs(area - median); });
    return samples[static_cast<size_t>(closest - areas.begin())];
}

/** @brief Find roughly how each part is turned, from its unwrapped shape. */
[[nodiscard]] static bool FindPoses(std::vector<Sample>& samples, int iSymmetry, const std::stop_token& stopToken)
{
    cv::Mat average = PickStart(samples).unwrapped;
    for (int iRound = 0; iRound < AVERAGING_ROUNDS; ++iRound)
    {
        cv::Mat sum = cv::Mat::zeros(average.size(), CV_32FC1);
        const bool bDone = DoForEach(samples, stopToken, [&](Sample& sample) {
            const int iSteps = cvRound(part::FindAngle(sample.unwrapped, average) * part::ANGLE_STEPS / FULL_TURN) % part::ANGLE_STEPS;
            sample.pose = {.center = sample.shape.center, .angle = iSteps * FULL_TURN / part::ANGLE_STEPS};
            cv::accumulate(TurnBack(sample.unwrapped, iSteps), sum);
        });
        if (!bDone)
        {
            return false;
        }
        // To turn the sum gives the same as to turn every part and add it up.
        average = cv::Mat::zeros(sum.size(), CV_32FC1);
        for (int iTurn = 0; iTurn < iSymmetry; ++iTurn)
        {
            average += TurnBack(sum, cvRound(static_cast<double>(iTurn) * part::ANGLE_STEPS / iSymmetry));
        }
    }
    return true;
}

/** @brief Average one of the masks of every part, as the part lies now and turned to every position that looks the same. */
static std::optional<cv::Mat> AverageMasks(const std::vector<Sample>& samples, cv::Mat part::Shape::* pMask, int iSymmetry, const std::stop_token& stopToken)
{
    cv::Mat sum = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_32FC1);
    if (!DoForEach(samples, stopToken, [&](const Sample& sample) { cv::accumulate(part::MakeUprightMap(sample.shape.*pMask, sample.pose), sum); }))
    {
        return std::nullopt;
    }
    cv::Mat total = cv::Mat::zeros(sum.size(), CV_32FC1);
    for (const cv::Mat& turned : part::RotateBySymmetry(sum, iSymmetry))
    {
        total += turned;
    }
    cv::Mat average;
    total.convertTo(average, CV_8U, 1.0 / (static_cast<double>(samples.size()) * iSymmetry));
    return average;
}

/**
 * @brief Line every part up with the average of all.
 * @return Average of the filled shapes, or nothing when asked to stop.
 */
static std::optional<cv::Mat> LineUp(std::vector<Sample>& samples, int iSymmetry, const std::stop_token& stopToken)
{
    if (!FindPoses(samples, iSymmetry, stopToken))
    {
        return std::nullopt;
    }
    for (int iRound = 0; iRound < AVERAGING_ROUNDS; ++iRound)
    {
        const std::optional<cv::Mat> solid = AverageMasks(samples, &part::Shape::solid, iSymmetry, stopToken);
        if (!solid.has_value())
        {
            return std::nullopt;
        }
        const part::CReferenceShape reference = part::CReferenceShape::Create(*solid);
        if (!DoForEach(samples, stopToken, [&](Sample& sample) { sample.pose = part::Refine(sample.pose, sample.shape.solid, reference.GetOutline()); }))
        {
            return std::nullopt;
        }
    }
    return AverageMasks(samples, &part::Shape::solid, iSymmetry, stopToken);
}

/** @brief Keep only what covers the average as a part does. */
[[nodiscard]] static bool LeaveOutOtherObjects(std::vector<Sample>& samples, const cv::Mat& solid, const std::stop_token& stopToken)
{
    std::vector<Sample> parts;
    const bool bDone = DoForEach(samples, stopToken, [&](const Sample& sample) {
        if (part::MeasureOverlap(part::MakeUprightMap(sample.shape.solid, sample.pose), solid) >= part::MINIMUM_OVERLAP)
        {
            parts.push_back(sample);
        }
    });
    samples = std::move(parts);
    return bDone;
}

/**
 * @brief Line up the parts, and leave out the images that show something else.
 * @return Averages of the parts that are left, or why there is no reference.
 */
static std::expected<Masks, ReferenceBuildFailure> FindMasks(std::vector<Sample>& samples, int iSymmetry, const std::stop_token& stopToken)
{
    const size_t foundCount = samples.size();
    std::optional<cv::Mat> solid = foundCount > 0 ? LineUp(samples, iSymmetry, stopToken) : cv::Mat{};
    if (!solid.has_value() || !LeaveOutOtherObjects(samples, *solid, stopToken))
    {
        return CANCELLED;
    }
    if (samples.size() < CReferenceBuilder::MINIMUM_IMAGES)
    {
        return std::unexpected{ReferenceBuildFailure{.error = ReferenceBuildError::TooFewImages, .usableCount = samples.size()}};
    }
    // With the same images, it would come out the same again.
    if (samples.size() < foundCount)
    {
        solid = LineUp(samples, iSymmetry, stopToken);
    }
    const std::optional<cv::Mat> open = solid.has_value() ? AverageMasks(samples, &part::Shape::open, iSymmetry, stopToken) : std::nullopt;
    if (!open.has_value())
    {
        return CANCELLED;
    }
    return Masks{.solid = *solid, .open = *open};
}

/** @brief Measure the values of every part and drop its pictures, which take as much memory. */
static std::optional<std::vector<NormalImage>> MeasureImages(std::vector<Sample>& samples, const cv::Mat& inside, const std::stop_token& stopToken)
{
    std::vector<NormalImage> images;
    const bool bDone = DoForEach(samples, stopToken, [&](Sample& sample) {
        const cv::Mat values = comparison::MeasureValues(part::MakeUpright(sample.pixels, sample.pose));
        images.push_back({.values = comparison::SubtractMedianRatios(values, inside), .group = images.size() % GROUP_COUNT});
        sample = Sample{};
    });
    return bDone ? std::optional{std::move(images)} : std::nullopt;
}

static std::optional<GroupSums> AddUp(const std::vector<NormalImage>& images, int iSymmetry, const std::stop_token& stopToken)
{
    GroupSums sums;
    const bool bDone = DoForEach(images, stopToken, [&](const NormalImage& image) {
        Sums& group = sums.at(image.group);
        for (const cv::Mat& turned : part::RotateBySymmetry(image.values, iSymmetry))
        {
            cv::accumulate(turned, group.values);
            cv::accumulateSquare(turned, group.squares);
            ++group.iCount;
        }
    });
    return bDone ? std::optional{std::move(sums)} : std::nullopt;
}

/** @brief Find the mean and the spread of all groups, or of all but one. */
static Statistics FindStatistics(const GroupSums& sums, std::optional<size_t> leftOut)
{
    Sums total;
    for (size_t group = 0; group < sums.size(); ++group)
    {
        if (group != leftOut)
        {
            total.values += sums.at(group).values;
            total.squares += sums.at(group).squares;
            total.iCount += sums.at(group).iCount;
        }
    }
    const cv::Mat mean = total.values / total.iCount;
    // Rounding can bring the variance of equal values below 0.
    cv::Mat spread = cv::max(total.squares / total.iCount - mean.mul(mean), 0.0);
    cv::sqrt(spread, spread);
    Statistics statistics;
    mean.convertTo(statistics.mean, CV_32F);
    spread.convertTo(statistics.spread, CV_32F);
    return statistics;
}

/** @brief Find what is normal, and how much each image differs from what is normal without its own group. */
static std::optional<Norm> FindNorm(const std::vector<NormalImage>& images, const cv::Mat& inside, int iSymmetry, const std::stop_token& stopToken)
{
    const std::optional<GroupSums> sums = AddUp(images, iSymmetry, stopToken);
    if (!sums.has_value())
    {
        return std::nullopt;
    }
    std::vector<CComparison> comparisons;
    for (size_t group = 0; group < sums->size(); ++group)
    {
        const Statistics others = FindStatistics(*sums, group);
        comparisons.push_back(CComparison::Create(others.mean, others.spread, inside));
    }
    Norm norm{.statistics = FindStatistics(*sums, std::nullopt)};
    const bool bDone = DoForEach(images, stopToken, [&](const NormalImage& image) {
        const RuleMaps maps = comparisons[image.group].Compare(image.values);
        const auto measure = [](const cv::Mat& map) { return std::log(std::max(comparison::GetScore(map), LEAST_SCORE)); };
        norm.logScores.emplace_back(measure(maps[0]), measure(maps[1]), measure(maps[2]));
    });
    return bDone ? std::optional{std::move(norm)} : std::nullopt;
}

/** @brief Find the score of each rule that few normal images exceed. */
static std::array<double, 3> FindLimits(const std::vector<cv::Vec3d>& logScores)
{
    cv::Scalar mean;
    cv::Scalar deviation;
    cv::meanStdDev(logScores, mean, deviation);
    std::array<double, 3> limits{};
    for (int iRule = 0; iRule < 3; ++iRule)
    {
        limits.at(static_cast<size_t>(iRule)) = std::exp(mean[iRule] + LIMIT_DEVIATIONS * deviation[iRule]);
    }
    return limits;
}

/**
 * @brief Take the images out whose shape or lightness is far from what the other images show.
 * @return Lightness of the images that were taken out.
 */
static std::vector<cv::Mat> TakeOutOtherShapes(std::vector<NormalImage>& images, const std::vector<cv::Vec3d>& logScores)
{
    std::vector<double> scores;
    for (const cv::Vec3d& logScore : logScores)
    {
        scores.push_back(logScore[0]);
    }
    const double median = FindMedian(scores);
    std::vector<double> distances;
    for (const double score : scores)
    {
        distances.push_back(std::abs(score - median));
    }
    const double limit = median + OTHER_SHAPE_DEVIATIONS * DEVIATIONS_PER_MEDIAN * FindMedian(distances);

    std::vector<cv::Mat> otherShapes;
    std::vector<NormalImage> others;
    for (size_t index = 0; index < images.size(); ++index)
    {
        if (scores[index] > limit)
        {
            cv::extractChannel(images[index].values, otherShapes.emplace_back(), 0);
        }
        else
        {
            others.push_back(images[index]);
        }
    }
    images = std::move(others);
    return otherShapes;
}

/** @brief Find what images are compared with, from the parts as they lie now. */
static std::optional<NormalValues> FindNormalValues(std::vector<Sample>& samples, const cv::Mat& inside, int iSymmetry, const std::stop_token& stopToken)
{
    std::optional<std::vector<NormalImage>> images = MeasureImages(samples, inside, stopToken);
    std::optional<Norm> norm = images.has_value() ? FindNorm(*images, inside, iSymmetry, stopToken) : std::nullopt;
    if (!norm.has_value())
    {
        return std::nullopt;
    }
    std::vector<cv::Mat> otherShapes = TakeOutOtherShapes(*images, norm->logScores);
    if (!otherShapes.empty())
    {
        norm = FindNorm(*images, inside, iSymmetry, stopToken);
    }
    if (!norm.has_value())
    {
        return std::nullopt;
    }
    return NormalValues{.statistics = norm->statistics, .limits = FindLimits(norm->logScores), .otherShapes = std::move(otherShapes)};
}

/** @brief Make the reference as the last thing before returning it, unless asked to stop by then. */
static std::expected<CReference, ReferenceBuildFailure> MakeReference(ReferenceData data, const std::stop_token& stopToken)
{
    std::expected<CReference, std::string> reference = CReference::Create(std::move(data));
    if (!reference.has_value())
    {
        throw std::invalid_argument{"A reference cannot have this value: " + reference.error()};
    }
    if (stopToken.stop_requested())
    {
        return CANCELLED;
    }
    return std::move(*reference);
}

bool CReferenceBuilder::Survey(size_t index, const cv::Mat& image)
{
    if (m_imageSize.empty())
    {
        m_imageSize = image.size();
    }
    if (image.size() != m_imageSize)
    {
        return false;
    }
    const part::SearchPicture picture = part::MakeSearchPicture(image);
    std::for_each(picture.pixels.begin<uchar>(), picture.pixels.end<uchar>(), [this](uchar gray) { ++m_histogram.at(gray); });
    m_searchPictures.insert_or_assign(index, picture);
    return true;
}

std::expected<std::vector<size_t>, ReferenceBuildFailure> CReferenceBuilder::FindParts(std::stop_token stopToken)
{
    m_iLevel = FindLevel(m_histogram);
    std::vector<size_t> indices;
    std::vector<double> radii;
    const bool bDone = DoForEach(m_searchPictures, stopToken, [&](const auto& entry) {
        const auto& [index, picture] = entry;
        if (const std::optional<part::Location> location = part::Locate(picture, m_iLevel); location.has_value())
        {
            m_centers.insert_or_assign(index, location->center);
            indices.push_back(index);
            radii.push_back(location->outerRadius);
        }
    });
    if (!bDone)
    {
        return CANCELLED;
    }
    m_searchPictures.clear();
    if (!radii.empty())
    {
        m_scale = part::OUTER_RADIUS / FindMedian(radii);
    }
    return indices;
}

void CReferenceBuilder::Add(size_t index, const cv::Mat& image)
{
    const auto center = m_centers.find(index);
    if (center == m_centers.end() || image.size() != m_imageSize)
    {
        throw std::invalid_argument{"The image is not one that the first reading left."};
    }
    const part::WorkingPicture picture = part::MakeWorkingPicture(image, center->second, m_scale);
    if (const std::optional<part::Shape> shape = part::FindShape(picture, m_iLevel); shape.has_value())
    {
        m_cutOuts.insert_or_assign(index, CutOut{.pixels = picture.pixels, .shape = *shape});
    }
}

std::expected<CReference, ReferenceBuildFailure> CReferenceBuilder::Finish(const std::string& sName, const LocalTime& createdAt, std::stop_token stopToken)
{
    std::optional<std::vector<Sample>> samples = MakeSamples(m_cutOuts, stopToken);
    // The samples alone hold the pictures from here on, so that each is freed once it is used up.
    m_cutOuts.clear();
    const std::optional<int> symmetry = samples.has_value() ? FindCommonSymmetry(*samples, stopToken) : std::nullopt;
    if (!symmetry.has_value())
    {
        return CANCELLED;
    }
    const std::expected<Masks, ReferenceBuildFailure> masks = FindMasks(*samples, *symmetry, stopToken);
    if (!masks.has_value())
    {
        return std::unexpected{masks.error()};
    }
    const int iImageCount = static_cast<int>(samples->size());
    std::optional<NormalValues> normal = FindNormalValues(*samples, comparison::FindInside(masks->open), *symmetry, stopToken);
    if (!normal.has_value())
    {
        return CANCELLED;
    }
    ReferenceData data{
        .sName = sName,
        .createdAt = createdAt,
        .iImageCount = iImageCount,
        .iImageWidth = m_imageSize.width,
        .iImageHeight = m_imageSize.height,
        .iLevel = m_iLevel,
        .scale = m_scale,
        .iSymmetry = *symmetry,
        .solid = masks->solid,
        .open = masks->open,
        .mean = normal->statistics.mean,
        .spread = normal->statistics.spread,
        .limits = normal->limits,
        .otherShapes = std::move(normal->otherShapes),
    };
    return MakeReference(std::move(data), stopToken);
}
