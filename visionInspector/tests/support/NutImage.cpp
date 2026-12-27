#include "NutImage.h"

#include <algorithm>
#include <cmath>
#include <numbers>

// Lengths are in pixels at a scale of 1, brightness is in gray levels.
static constexpr double HOLE_RADIUS = 95.0;
static constexpr double BEVEL_RADIUS = 120.0;
static constexpr double BODY_RADIUS = 200.0;
static constexpr double WING_HALF_WIDTH = 60.0;
static constexpr double WING_ROOT_RADIUS = 170.0;
static constexpr double SHORT_WING_LENGTH = 270.0;
static constexpr double FIRST_WING_ANGLE = 45.0;
static constexpr double BAR_HALF_LENGTH = 250.0;
static constexpr double BAR_HALF_WIDTH = 80.0;
static const cv::Vec3d BACKGROUND_COLOR{22.0, 24.0, 20.0};
static const cv::Vec3d BODY_COLOR{135.0, 150.0, 140.0};
static const cv::Vec3d BEVEL_COLOR{155.0, 172.0, 161.0};
static const cv::Vec3d LINE_COLOR{8.0, 8.0, 8.0};
static const cv::Vec3d STAIN_GAIN{0.6, 0.6, 0.6};
// Less green, made up by red so that the brightness stays about the same.
static const cv::Vec3d DISCOLORATION_GAIN{1.0, 0.92, 1.2};

static cv::Point2d Rotate(cv::Point2d point, double angle)
{
    const double radians = angle * std::numbers::pi / 180.0;
    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);
    return {cosine * point.x - sine * point.y, sine * point.x + cosine * point.y};
}

/** @brief Measure how far a point is outside a wing that points to the right; negative inside. */
static double MeasureWing(cv::Point2d point, double length)
{
    return std::max({std::abs(point.y) - WING_HALF_WIDTH, cv::norm(point) - length, -point.x});
}

/** @brief Measure how far a point is outside the nut; negative inside. */
static double MeasureNut(const NutImage& nut, cv::Point2d point)
{
    const double radius = cv::norm(point);
    double distance = radius - BODY_RADIUS;
    for (int iWing = 0; iWing < 4; ++iWing)
    {
        cv::Point2d alongWing = Rotate(point, -FIRST_WING_ANGLE - 90.0 * iWing);
        double length = NUT_OUTER_RADIUS;
        if (iWing == 0)
        {
            const cv::Point2d root{WING_ROOT_RADIUS, 0.0};
            alongWing = root + Rotate(alongWing - root, -nut.bentWingAngle);
            length = nut.subject == NutSubject::VariantNut ? SHORT_WING_LENGTH : NUT_OUTER_RADIUS;
        }
        distance = std::min(distance, MeasureWing(alongWing, length));
    }
    return std::max(distance, HOLE_RADIUS - radius);
}

/** @brief Measure how far a point is outside what lies in the image; negative inside. */
static double MeasureSubject(const NutImage& nut, cv::Point2d point)
{
    if (nut.subject == NutSubject::OtherObject)
    {
        return std::max(std::abs(point.x) - BAR_HALF_LENGTH, std::abs(point.y) - BAR_HALF_WIDTH);
    }
    return MeasureNut(nut, point);
}

static double MeasureLine(const NutLine& line, cv::Point2d point)
{
    const cv::Point2d direction = line.end - line.start;
    const double position = std::clamp((point - line.start).dot(direction) / direction.dot(direction), 0.0, 1.0);
    return cv::norm(point - line.start - position * direction) - line.width / 2.0;
}

/** @brief Tell how much of a pixel is covered by something whose edge is this far away, in pixels at a scale of 1. */
static double MeasureCover(double distance, double scale)
{
    return std::clamp(0.5 - distance * scale, 0.0, 1.0);
}

static cv::Vec3d Mix(const cv::Vec3d& under, const cv::Vec3d& over, double cover)
{
    return under * (1.0 - cover) + over * cover;
}

static cv::Vec3d FindSurfaceColor(const NutImage& nut, cv::Point2d point)
{
    cv::Vec3d color = Mix(BODY_COLOR, BEVEL_COLOR, MeasureCover(cv::norm(point) - BEVEL_RADIUS, nut.scale));
    for (const NutSpot& stain : nut.stains)
    {
        color = Mix(color, color.mul(STAIN_GAIN), MeasureCover(cv::norm(point - stain.center) - stain.radius, nut.scale));
    }
    for (const NutSpot& spot : nut.discolorations)
    {
        color = Mix(color, color.mul(DISCOLORATION_GAIN), MeasureCover(cv::norm(point - spot.center) - spot.radius, nut.scale));
    }
    if (nut.blackLine.has_value())
    {
        color = Mix(color, LINE_COLOR, MeasureCover(MeasureLine(*nut.blackLine, point), nut.scale));
    }
    return color;
}

static void AddNoise(cv::Mat& image, const NutImage& nut)
{
    cv::RNG random{nut.noiseSeed};
    cv::Mat noise{image.size(), CV_16SC3};
    random.fill(noise, cv::RNG::NORMAL, cv::Scalar::all(0.0), cv::Scalar::all(nut.noise));
    cv::add(image, noise, image, cv::noArray(), CV_8U);
}

cv::Mat DrawNutImage(const NutImage& nut)
{
    cv::Mat image{nut.size, CV_8UC3, cv::Scalar{BACKGROUND_COLOR}};
    if (nut.subject != NutSubject::Nothing)
    {
        image.forEach<cv::Vec3b>([&nut](cv::Vec3b& pixel, const int* pPosition) {
            const cv::Point2d offset = cv::Point2d(pPosition[1], pPosition[0]) - nut.center;
            // Far from the center there is only background, which most of a large image is.
            if (cv::norm(offset) > 1.2 * NUT_OUTER_RADIUS * nut.scale)
            {
                return;
            }
            const cv::Point2d point = Rotate(offset, -nut.angle) / nut.scale;
            const double cover = MeasureCover(MeasureSubject(nut, point), nut.scale);
            pixel = Mix(BACKGROUND_COLOR, FindSurfaceColor(nut, point), cover);
        });
    }
    if (nut.noise > 0.0)
    {
        AddNoise(image, nut);
    }
    return image;
}

cv::Point2d FindInImage(const NutImage& nut, cv::Point2d point)
{
    return nut.center + nut.scale * Rotate(point, nut.angle);
}
