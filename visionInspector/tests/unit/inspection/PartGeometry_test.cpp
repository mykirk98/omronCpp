#include "PartGeometry.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "NutImage.h"

/** @brief Read the gray level at a point of the nut. */
static double GetGrayAt(const cv::Mat& image, const NutImage& nut, cv::Point2d point)
{
    const cv::Point2d position = FindInImage(nut, point);
    const cv::Vec3b& pixel = image.at<cv::Vec3b>(cvRound(position.y), cvRound(position.x));
    return (pixel[0] + pixel[1] + pixel[2]) / 3.0;
}

/** @brief Point of the nut at a distance from its center, in a direction measured clockwise from the right. */
static cv::Point2d MakePoint(double radius, double angle)
{
    return {radius * std::cos(angle * CV_PI / 180.0), radius * std::sin(angle * CV_PI / 180.0)};
}

static constexpr int LEVEL = 80;

static std::optional<part::Location> LocateNut(const NutImage& nut)
{
    return part::Locate(part::MakeSearchPicture(DrawNutImage(nut)), LEVEL);
}

TEST(LocateTest, shouldLookInAPictureWhoseShortSideIs700Pixels)
{
    const part::SearchPicture shrunk = part::MakeSearchPicture(cv::Mat{3000, 4096, CV_8UC3, cv::Scalar::all(50)});
    const part::SearchPicture enlarged = part::MakeSearchPicture(cv::Mat{480, 350, CV_8UC1, cv::Scalar::all(50)});

    EXPECT_EQ(shrunk.pixels.size(), cv::Size(956, 700));
    EXPECT_EQ(shrunk.pixels.type(), CV_8UC1);
    EXPECT_DOUBLE_EQ(shrunk.scale, 700.0 / 3000.0);
    EXPECT_EQ(enlarged.pixels.size(), cv::Size(700, 960));
    EXPECT_DOUBLE_EQ(enlarged.scale, 2.0);
}

TEST(LocateTest, shouldBlurThePicture)
{
    cv::Mat image = cv::Mat::zeros(700, 700, CV_8UC1);
    image.colRange(350, 700).setTo(200);

    const part::SearchPicture picture = part::MakeSearchPicture(image);

    // A Gaussian of 2 pixels leaves 89% of the step at 2.5 pixels from it.
    EXPECT_NEAR(picture.pixels.at<uchar>(350, 352), 200.0 * 0.894, 2.0);
}

TEST(LocateTest, shouldFindTheCenterAndTheOuterRadiusInPixelsOfTheImage)
{
    const NutImage nut{.size = {4096, 3000}, .center = {1900.0, 1300.0}, .angle = 20.0, .scale = 3.0};

    const std::optional<part::Location> location = LocateNut(nut);

    ASSERT_TRUE(location.has_value());
    EXPECT_LT(cv::norm(location->center - nut.center), 1.0);
    EXPECT_NEAR(location->outerRadius, 3.0 * NUT_OUTER_RADIUS, 6.0);
}

TEST(LocateTest, shouldNotCountASmallBumpInTheOuterRadius)
{
    cv::Mat image = DrawNutImage({.noise = 0.0});
    const cv::Point2d center{349.5, 349.5};
    cv::line(image, center + MakePoint(300.0, 45.0), center + MakePoint(311.0, 45.0), cv::Scalar::all(150), 4);

    const std::optional<part::Location> location = part::Locate(part::MakeSearchPicture(image), LEVEL);

    ASSERT_TRUE(location.has_value());
    EXPECT_NEAR(location->outerRadius, NUT_OUTER_RADIUS, 1.5);
}

/** @brief Make a search picture of two squares that touch at a corner only. */
static part::SearchPicture MakeTouchingSquares(int iGray)
{
    cv::Mat pixels{700, 700, CV_8UC1, cv::Scalar{20}};
    pixels(cv::Rect{100, 100, 100, 100}).setTo(iGray);
    pixels(cv::Rect{200, 200, 100, 100}).setTo(iGray);
    return {.pixels = pixels, .scale = 1.0};
}

TEST(LocateTest, shouldJoinWhatTouchesAtACorner)
{
    const std::optional<part::Location> location = part::Locate(MakeTouchingSquares(150), LEVEL);

    ASSERT_TRUE(location.has_value());
    EXPECT_LT(cv::norm(location->center - cv::Point2d{199.5, 199.5}), 0.5);
}

TEST(LocateTest, shouldTakeOnlyWhatIsBrighterThanTheLevel)
{
    EXPECT_FALSE(part::Locate(MakeTouchingSquares(LEVEL), LEVEL).has_value());
    EXPECT_TRUE(part::Locate(MakeTouchingSquares(LEVEL + 1), LEVEL).has_value());
}

TEST(LocateTest, shouldNotStretchANutToTheEdgeItIsCloseTo)
{
    // The tip of the left wing is 5 pixels from the edge.
    const NutImage nut{.center = {279.5, 349.5}, .angle = 45.0, .scale = 0.9};

    const std::optional<part::Location> location = LocateNut(nut);

    ASSERT_TRUE(location.has_value());
    EXPECT_NEAR(location->outerRadius, 0.9 * NUT_OUTER_RADIUS, 0.01 * 0.9 * NUT_OUTER_RADIUS);
    EXPECT_LT(cv::norm(location->center - nut.center), 0.5);
}

TEST(LocateTest, shouldFindTheSameInAGrayImage)
{
    cv::Mat gray;
    cv::cvtColor(DrawNutImage({}), gray, cv::COLOR_BGR2GRAY);

    const std::optional<part::Location> location = part::Locate(part::MakeSearchPicture(gray), LEVEL);

    ASSERT_TRUE(location.has_value());
    EXPECT_EQ(location->center, LocateNut({})->center);
}

TEST(LocateTest, shouldTakeTheLargestOfSeveralBrightObjects)
{
    const NutImage nut{.size = {1200, 900}, .center = {400.0, 450.0}};
    cv::Mat image = DrawNutImage(nut);
    cv::circle(image, {1000, 450}, 120, cv::Scalar::all(200), cv::FILLED);

    const std::optional<part::Location> location = part::Locate(part::MakeSearchPicture(image), LEVEL);

    ASSERT_TRUE(location.has_value());
    EXPECT_LT(cv::norm(location->center - nut.center), 1.0);
}

TEST(LocateTest, shouldFindTheCenterWhenABlackLineBreaksTheOutline)
{
    NutImage nut;
    nut.blackLine = NutLine{.start = {-60.0, -20.0}, .end = {-330.0, 60.0}, .width = 12.0};

    const std::optional<part::Location> location = LocateNut(nut);

    ASSERT_TRUE(location.has_value());
    EXPECT_LT(cv::norm(location->center - nut.center), 1.0);
}

TEST(LocateTest, shouldFindNothingInAnEmptyImage)
{
    EXPECT_FALSE(LocateNut({.subject = NutSubject::Nothing}).has_value());
}

TEST(LocateTest, shouldFindNothingWhenTheNutTouchesAnyEdge)
{
    const cv::Size size{1000, 800};
    for (const cv::Point2d center : {cv::Point2d{200.0, 400.0}, {800.0, 400.0}, {500.0, 200.0}, {500.0, 600.0}})
    {
        EXPECT_FALSE(LocateNut({.size = size, .center = center}).has_value()) << "center " << center;
    }
    EXPECT_TRUE(LocateNut({.size = size, .center = {500.0, 400.0}}).has_value());
}

TEST(LocateTest, shouldFindNothingSmallerThan400Pixels)
{
    // The filled shape of a nut at a scale of 1 covers about 176000 pixels.
    EXPECT_FALSE(LocateNut({.scale = 0.04, .noise = 0.0}).has_value());
    EXPECT_TRUE(LocateNut({.scale = 0.06, .noise = 0.0}).has_value());
}

TEST(MakeWorkingPictureTest, shouldCutTheSurroundingsAtTheScaleOfTheReference)
{
    // 350 / 0.99 rounded up and 4 more is 358 pixels on each side of the center.
    const part::WorkingPicture picture = part::MakeWorkingPicture(DrawNutImage({}), {349.6, 350.4}, 0.99);

    EXPECT_EQ(picture.pixels.size(), cv::Size(710, 710));
    EXPECT_EQ(picture.pixels.type(), CV_8UC3);
    EXPECT_EQ(picture.origin, cv::Point(350 - 358, 350 - 358));
    EXPECT_DOUBLE_EQ(picture.scale, 0.99);
}

TEST(MakeWorkingPictureTest, shouldRepeatTheEdgeOfTheImageOutsideIt)
{
    cv::Mat image{700, 700, CV_8UC1, cv::Scalar{60}};
    image.col(0).setTo(200);

    const part::WorkingPicture picture = part::MakeWorkingPicture(image, {300.0, 350.0}, 1.0);

    EXPECT_EQ(picture.origin.x, 300 - 354);
    EXPECT_EQ(picture.pixels.at<uchar>(300, 0), 200);
    EXPECT_EQ(picture.pixels.at<uchar>(300, 54), 200);
    EXPECT_EQ(picture.pixels.at<uchar>(300, 55), 60);
}

/** @brief Cut out a nut that `Locate` is not needed for, at the scale that gives it the size of the reference. */
static part::WorkingPicture CutOut(const NutImage& nut)
{
    return part::MakeWorkingPicture(DrawNutImage(nut), nut.center, 1.0 / nut.scale);
}

/** @brief Find where a point of the nut is in the working picture. */
static cv::Point2d FindInPicture(const part::WorkingPicture& picture, const NutImage& nut, cv::Point2d point)
{
    const cv::Point2d halfPixel{0.5, 0.5};
    return (FindInImage(nut, point) - cv::Point2d(picture.origin) + halfPixel) * picture.scale - halfPixel;
}

TEST(FindShapeTest, shouldFindTheShapeWithAndWithoutTheHole)
{
    const NutImage nut{.size = {1600, 1200}, .center = {700.0, 600.0}, .angle = 5.0, .scale = 1.5};
    const part::WorkingPicture picture = CutOut(nut);

    const std::optional<part::Shape> shape = part::FindShape(picture, LEVEL);

    ASSERT_TRUE(shape.has_value());
    const cv::Point center{FindInPicture(picture, nut, {0.0, 0.0})};
    const cv::Point wing{FindInPicture(picture, nut, MakePoint(295.0, 45.0))};
    const cv::Point background{FindInPicture(picture, nut, MakePoint(295.0, 90.0))};
    EXPECT_EQ(shape->solid.size(), picture.pixels.size());
    EXPECT_EQ(shape->solid.at<uchar>(center), 255);
    EXPECT_EQ(shape->solid.at<uchar>(wing), 255);
    EXPECT_EQ(shape->solid.at<uchar>(background), 0);
    EXPECT_EQ(shape->open.at<uchar>(center), 0);
    EXPECT_EQ(shape->open.at<uchar>(wing), 255);
    EXPECT_EQ(shape->open.at<uchar>(background), 0);
    EXPECT_LT(cv::norm(shape->center - FindInPicture(picture, nut, {0.0, 0.0})), 0.5);
}

TEST(FindShapeTest, shouldFillABlackLineInTheSolidShapeOnly)
{
    NutImage nut;
    nut.blackLine = NutLine{.start = {-60.0, -20.0}, .end = {-330.0, 60.0}, .width = 12.0};
    const part::WorkingPicture picture = CutOut(nut);

    const std::optional<part::Shape> shape = part::FindShape(picture, LEVEL);

    ASSERT_TRUE(shape.has_value());
    const cv::Point center{FindInPicture(picture, nut, {0.0, 0.0})};
    const cv::Point onLine{FindInPicture(picture, nut, {-150.0, 6.7})};
    EXPECT_EQ(shape->solid.at<uchar>(center), 255);
    EXPECT_EQ(shape->solid.at<uchar>(onLine), 255);
    EXPECT_EQ(shape->open.at<uchar>(center), 0);
    EXPECT_EQ(shape->open.at<uchar>(onLine), 0);
}

TEST(FindShapeTest, shouldFindNothingWithoutAPart)
{
    EXPECT_FALSE(part::FindShape(CutOut({.subject = NutSubject::Nothing}), LEVEL).has_value());
}

/** @brief Unwrap the shape of a nut around its center. */
static cv::Mat UnwrapNut(const NutImage& nut)
{
    const std::optional<part::Shape> shape = part::FindShape(CutOut(nut), LEVEL);
    return part::Unwrap(shape->solid, shape->center);
}

/** @brief Measure how far two angles are apart when turns by `period` look the same, in degrees. */
static double MeasureAngleDifference(double left, double right, double period)
{
    return std::abs(std::remainder(left - right, period));
}

TEST(UnwrapTest, shouldGiveARowForEveryRadiusAndAColumnForEveryQuarterDegree)
{
    // A half disk of radius 200 to the right of the center.
    cv::Mat solid = cv::Mat::zeros(710, 710, CV_8UC1);
    cv::circle(solid, {355, 355}, 200, cv::Scalar{255}, cv::FILLED);
    solid.colRange(0, 355).setTo(0);

    const cv::Mat unwrapped = part::Unwrap(solid, {355.0, 355.0});

    EXPECT_EQ(unwrapped.size(), cv::Size(1440, 230));
    EXPECT_EQ(unwrapped.type(), CV_8UC1);
    EXPECT_EQ(unwrapped.at<uchar>(0, 0), 255);
    EXPECT_EQ(unwrapped.at<uchar>(88, 340), 255); // radius 198, 85 degrees
    EXPECT_EQ(unwrapped.at<uchar>(92, 340), 0);   // radius 202
    EXPECT_EQ(unwrapped.at<uchar>(88, 380), 0);   // 95 degrees
}

TEST(UnwrapTest, shouldLeaveNothingOutsideThePicture)
{
    const cv::Mat solid{710, 710, CV_8UC1, cv::Scalar{255}};

    // Leave memory behind that is not zero, for the next call to use.
    EXPECT_EQ(part::Unwrap(solid, {354.5, 354.5}).at<uchar>(200, 0), 255);
    // Toward the right the picture ends 209 pixels from the center.
    const cv::Mat unwrapped = part::Unwrap(solid, {500.0, 355.0});

    EXPECT_EQ(unwrapped.at<uchar>(90, 0), 255);
    EXPECT_EQ(cv::countNonZero(unwrapped.col(0).rowRange(102, 230)), 0);
}

TEST(FindAngleTest, shouldFindTheTurnFinerThanOneStep)
{
    const cv::Mat reference = UnwrapNut({});
    for (const double angle : {0.0, 0.1, 10.0, 33.3, 62.6, 89.9})
    {
        EXPECT_LT(MeasureAngleDifference(part::FindAngle(UnwrapNut({.angle = angle}), reference), angle, 90.0), 0.1) << "angle " << angle;
    }
}

TEST(FindAngleTest, shouldFindTheTurnOfAPartWithoutSymmetry)
{
    const cv::Mat reference = UnwrapNut({.subject = NutSubject::VariantNut});
    for (const double angle : {5.0, 100.0, 200.0, 300.0})
    {
        const double found = part::FindAngle(UnwrapNut({.angle = angle, .subject = NutSubject::VariantNut}), reference);

        EXPECT_GE(found, 0.0);
        EXPECT_LE(found, 360.0);
        EXPECT_LT(MeasureAngleDifference(found, angle, 360.0), 0.1) << "angle " << angle;
    }
}

TEST(FindAngleTest, shouldAcceptAnAveragedReference)
{
    cv::Mat average;
    UnwrapNut({}).convertTo(average, CV_32F, 1.0 / 255.0);

    EXPECT_LT(MeasureAngleDifference(part::FindAngle(UnwrapNut({.angle = 15.0}), average), 15.0, 90.0), 0.1);
}

TEST(CountSymmetryTest, shouldBeFourForANutAtAnyAngle)
{
    for (const double angle : {0.0, 17.0, 45.0, 81.5})
    {
        EXPECT_EQ(part::CountSymmetry(UnwrapNut({.angle = angle})), 4) << "angle " << angle;
    }
}

TEST(CountSymmetryTest, shouldCountOtherShapes)
{
    cv::Mat disk = cv::Mat::zeros(710, 710, CV_8UC1);
    cv::circle(disk, {355, 355}, 250, cv::Scalar{255}, cv::FILLED);
    cv::Mat halfDisk = disk.clone();
    halfDisk.colRange(0, 355).setTo(0);

    EXPECT_EQ(part::CountSymmetry(part::Unwrap(disk, {355.0, 355.0})), 12);
    EXPECT_EQ(part::CountSymmetry(UnwrapNut({.subject = NutSubject::OtherObject})), 2);
    EXPECT_EQ(part::CountSymmetry(part::Unwrap(halfDisk, {355.0, 355.0})), 1);
}

TEST(CountSymmetryTest, shouldBeOneWhenNothingIsLeftToCompare)
{
    EXPECT_EQ(part::CountSymmetry(cv::Mat::zeros(230, 1440, CV_8UC1)), 1);
}

/** @brief Make the map of the filled shape of a nut that is not turned, with the center of the nut in its middle. */
static cv::Mat MakeSolidMap(const NutImage& nut, const part::WorkingPicture& picture)
{
    return part::MakeUprightMap(part::FindShape(picture, LEVEL)->solid, {.center = FindInPicture(picture, nut, {0.0, 0.0}), .angle = 0.0});
}

static const NutImage STRAIGHT_NUT{.noise = 0.0};

TEST(ReferenceShapeTest, shouldPickEvenlySpacedPointsOnTheOutline)
{
    cv::Mat solid = cv::Mat::zeros(350, 350, CV_8UC1);
    // In the upright picture the square reaches 200 pixels from the center to each side.
    solid(cv::Rect{75, 75, 200, 200}).setTo(255);

    const std::vector<cv::Point2d> outline = part::CReferenceShape::Create(solid).GetOutline();

    ASSERT_EQ(outline.size(), 720U);
    const double spacing = 4.0 * 400.0 / 720.0;
    for (size_t index = 0; index < outline.size(); ++index)
    {
        const cv::Point2d& point = outline[index];
        const double alongEdge = cv::norm(outline[(index + 1) % outline.size()] - point);
        EXPECT_NEAR(std::max(std::abs(point.x), std::abs(point.y)), 200.0, 1.5) << "point " << index;
        EXPECT_LT(alongEdge, 1.02 * spacing) << "point " << index;
        EXPECT_GT(alongEdge, spacing / std::numbers::sqrt2 - 0.05) << "point " << index;
    }
}

TEST(ReferenceShapeTest, shouldUnwrapTheShapeAsAPartIsUnwrapped)
{
    const part::CReferenceShape reference = part::CReferenceShape::Create(MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT)));

    const cv::Mat unwrapped = UnwrapNut(STRAIGHT_NUT);

    ASSERT_EQ(reference.GetUnwrapped().size(), unwrapped.size());
    EXPECT_LT(cv::norm(reference.GetUnwrapped(), unwrapped, cv::NORM_L1) / static_cast<double>(unwrapped.total()), 3.0);
}

TEST(ReferenceShapeTest, shouldKeepItsShapeWhenTheMapChanges)
{
    cv::Mat solid = MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT));
    const cv::Mat before = solid.clone();
    const part::CReferenceShape reference = part::CReferenceShape::Create(solid);

    solid.setTo(0);

    EXPECT_EQ(cv::norm(reference.GetSolid(), before, cv::NORM_INF), 0.0);
}

TEST(ReferenceShapeTest, shouldRejectAMapOfAnotherSizeOrFormat)
{
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat{})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat::zeros(300, 350, CV_8UC1))), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat::zeros(350, 300, CV_8UC1))), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat::zeros(700, 700, CV_8UC1))), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat::zeros(350, 350, CV_32FC1))), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(part::CReferenceShape::Create(cv::Mat::zeros(350, 350, CV_8UC3))), std::invalid_argument);
}

TEST(ReferenceShapeTest, shouldHaveNoOutlineWhenTheMapIsEmpty)
{
    EXPECT_TRUE(part::CReferenceShape::Create(cv::Mat::zeros(350, 350, CV_8UC1)).GetOutline().empty());
}

/** @brief Measure how far a pose puts a point of the nut from where it is, in pixels of the working picture. */
static double MeasureMiss(const part::Pose& pose, const part::WorkingPicture& picture, const NutImage& nut, cv::Point2d point)
{
    // A quarter turn looks the same, so take out as many as the pose has too many.
    const double turn = std::remainder(pose.angle - nut.angle, 90.0) * CV_PI / 180.0 + nut.angle * CV_PI / 180.0;
    const cv::Point2d turned{std::cos(turn) * point.x - std::sin(turn) * point.y, std::sin(turn) * point.x + std::cos(turn) * point.y};
    return cv::norm(pose.center + turned - FindInPicture(picture, nut, point));
}

TEST(RefineTest, shouldCorrectAMoveAndATurn)
{
    const part::CReferenceShape reference = part::CReferenceShape::Create(MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT)));
    const NutImage nut{.center = {347.3, 352.8}, .angle = 20.0};
    const part::WorkingPicture picture = CutOut(nut);
    const cv::Mat solid = part::FindShape(picture, LEVEL)->solid;
    const cv::Point2d center = FindInPicture(picture, nut, {0.0, 0.0});

    const part::Pose pose = part::Refine({.center = center + cv::Point2d{4.0, -3.0}, .angle = 21.0}, solid, reference.GetOutline());

    EXPECT_LT(cv::norm(pose.center - center), 0.5);
    EXPECT_NEAR(pose.angle, 20.0, 0.2);
}

TEST(RefineTest, shouldFitTheOtherWingsWhenOneIsBent)
{
    const part::CReferenceShape reference = part::CReferenceShape::Create(MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT)));
    for (const double bend : {-20.0, -8.0, 8.0, 20.0})
    {
        const NutImage nut{.angle = 30.0, .bentWingAngle = bend};
        const part::WorkingPicture picture = CutOut(nut);
        const part::Shape shape = part::FindShape(picture, LEVEL).value();

        const part::Pose pose = part::Refine({.center = shape.center, .angle = 31.0}, shape.solid, reference.GetOutline());

        for (const double wing : {135.0, 225.0, 315.0})
        {
            EXPECT_LT(MeasureMiss(pose, picture, nut, MakePoint(NUT_OUTER_RADIUS, wing)), 1.0) << "bend " << bend << ", wing " << wing;
        }
    }
}

/** @brief Refine from the center of a square whose outline fits, but for 60 more points on the right that lie inside it. */
static part::Pose RefineSquare(double depth)
{
    cv::Mat solid = cv::Mat::zeros(710, 710, CV_8UC1);
    solid(cv::Rect{155, 155, 401, 401}).setTo(255);
    std::vector<cv::Point2d> outline;
    for (int iPoint = 0; iPoint < 100; ++iPoint)
    {
        const double position = -148.5 + 3.0 * iPoint;
        outline.insert(outline.end(), {{-200.0, position}, {200.0, position}, {position, -200.0}, {position, 200.0}});
    }
    for (int iPoint = 0; iPoint < 60; ++iPoint)
    {
        outline.emplace_back(200.0 - depth, -147.5 + 5.0 * iPoint);
    }
    return part::Refine({.center = {355.0, 355.0}, .angle = 0.0}, solid, outline);
}

TEST(RefineTest, shouldCountEveryPointThatIsClose)
{
    // The least squares of 200 points that fit and 60 that ask for a move of 0.4 pixels.
    EXPECT_NEAR(RefineSquare(0.4).center.x, 355.0 + 60.0 * 0.4 / 260.0, 0.005);
}

TEST(RefineTest, shouldLeaveOutTheWorstPoints)
{
    EXPECT_NEAR(RefineSquare(0.8).center.x, 355.0, 0.005);
}

TEST(RefineTest, shouldKeepThePoseWhenThereIsNothingToFit)
{
    const cv::Mat full{710, 710, CV_8UC1, cv::Scalar{255}};
    const std::vector<cv::Point2d> outline = part::CReferenceShape::Create(MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT))).GetOutline();
    const part::Pose start{.center = {350.0, 351.0}, .angle = 7.0};

    const part::Pose withoutOutline = part::Refine(start, full, {});
    const part::Pose withoutEdge = part::Refine(start, full, outline);

    EXPECT_EQ(withoutOutline.center, start.center);
    EXPECT_EQ(withoutOutline.angle, start.angle);
    EXPECT_EQ(withoutEdge.center, start.center);
    EXPECT_EQ(withoutEdge.angle, start.angle);
}

TEST(MakeUprightTest, shouldPutThePartStraightInTheMiddle)
{
    const NutImage nut{.center = {352.0, 345.0}, .angle = 25.0, .noise = 0.0};
    const part::WorkingPicture picture = CutOut(nut);
    const part::Pose pose{.center = FindInPicture(picture, nut, {0.0, 0.0}), .angle = 25.0};

    const cv::Mat upright = part::MakeUpright(picture.pixels, pose);

    const cv::Mat straight = DrawNutImage(STRAIGHT_NUT);
    ASSERT_EQ(upright.size(), cv::Size(700, 700));
    ASSERT_EQ(upright.type(), CV_8UC3);
    EXPECT_LT(cv::norm(upright, straight, cv::NORM_L1) / static_cast<double>(upright.total() * 3), 0.5);
}

TEST(MakeUprightTest, shouldRepeatTheEdgeOutsideThePicture)
{
    const cv::Mat picture{710, 710, CV_8UC1, cv::Scalar{90}};

    const cv::Mat upright = part::MakeUpright(picture, {.center = {354.5, 354.5}, .angle = 45.0});

    EXPECT_EQ(cv::norm(upright, cv::Mat{700, 700, CV_8UC1, cv::Scalar{90}}, cv::NORM_INF), 0.0);
}

TEST(MakeUprightMapTest, shouldTurnTheMaskAndShrinkItToHalf)
{
    const NutImage nut{.center = {352.0, 345.0}, .angle = 25.0};
    const part::WorkingPicture picture = CutOut(nut);
    const part::Pose pose{.center = FindInPicture(picture, nut, {0.0, 0.0}), .angle = 25.0};

    const cv::Mat map = part::MakeUprightMap(part::FindShape(picture, LEVEL)->solid, pose);

    ASSERT_EQ(map.size(), cv::Size(350, 350));
    ASSERT_EQ(map.type(), CV_8UC1);
    EXPECT_GT(part::MeasureOverlap(map, MakeSolidMap(STRAIGHT_NUT, CutOut(STRAIGHT_NUT))), 0.99);
}

TEST(MakeUprightMapTest, shouldLeaveNothingOutsideThePicture)
{
    const cv::Mat mask{710, 710, CV_8UC1, cv::Scalar{255}};

    const cv::Mat map = part::MakeUprightMap(mask, {.center = {354.5, 354.5}, .angle = 45.0});

    EXPECT_EQ(map.at<uchar>(175, 175), 255);
    EXPECT_EQ(map.at<uchar>(5, 5), 0);
}

TEST(MeasureOverlapTest, shouldDivideTheSharedCellsByAllCells)
{
    cv::Mat solid = cv::Mat::zeros(350, 350, CV_8UC1);
    cv::Mat reference = solid.clone();
    solid(cv::Rect{100, 100, 100, 100}).setTo(255);
    reference(cv::Rect{150, 100, 100, 100}).setTo(128);
    reference(cv::Rect{0, 0, 350, 50}).setTo(127); // not more than half

    EXPECT_DOUBLE_EQ(part::MeasureOverlap(solid, reference), 5000.0 / 15000.0);
    EXPECT_DOUBLE_EQ(part::MeasureOverlap(solid, solid), 1.0);
}

TEST(MeasureOverlapTest, shouldBeZeroWhenBothMapsAreEmpty)
{
    const cv::Mat empty = cv::Mat::zeros(350, 350, CV_8UC1);

    EXPECT_DOUBLE_EQ(part::MeasureOverlap(empty, empty), 0.0);
}

TEST(RotateBySymmetryTest, shouldTurnTheMapToEveryPosition)
{
    cv::Mat map{350, 350, CV_32FC1, cv::Scalar{0.0}};
    map.at<float>(10, 200) = 5.0F;

    const std::vector<cv::Mat> maps = part::RotateBySymmetry(map, 4);

    ASSERT_EQ(maps.size(), 4U);
    EXPECT_EQ(cv::norm(maps[0], map, cv::NORM_INF), 0.0);
    for (const cv::Mat& turned : maps)
    {
        EXPECT_NEAR(cv::sum(turned)[0], 5.0, 0.01);
        const float highest = std::max({turned.at<float>(10, 200), turned.at<float>(200, 339), turned.at<float>(339, 149), turned.at<float>(149, 10)});
        EXPECT_NEAR(highest, 5.0F, 0.01F);
    }
    EXPECT_GT(cv::norm(maps[1], maps[3], cv::NORM_INF), 4.9);
}

TEST(RotateBySymmetryTest, shouldKeepTheFormatAndFillTheCorners)
{
    const cv::Mat values{350, 350, CV_32FC3, cv::Scalar{60.0, 0.1, -0.2}};

    const std::vector<cv::Mat> maps = part::RotateBySymmetry(values, 3);

    ASSERT_EQ(maps.size(), 3U);
    for (const cv::Mat& turned : maps)
    {
        EXPECT_LT(cv::norm(turned, values, cv::NORM_INF), 1e-4);
    }
}

/** @brief What `Align` needs to know about the nuts it looks for. */
struct NutGauge
{
    double scale = 1.0;
    part::CReferenceShape shape;
};

/** @brief Measure the reference from an image, as it is measured from the normal images. */
static NutGauge MakeGauge(NutImage nut)
{
    nut.center = {(nut.size.width - 1) / 2.0, (nut.size.height - 1) / 2.0};
    const double scale = part::OUTER_RADIUS / LocateNut(nut)->outerRadius;
    const part::WorkingPicture picture = part::MakeWorkingPicture(DrawNutImage(nut), nut.center, scale);
    return {.scale = scale, .shape = part::CReferenceShape::Create(MakeSolidMap(nut, picture))};
}

static std::optional<part::Alignment> AlignNut(const NutImage& nut, const NutGauge& gauge)
{
    return part::Align(DrawNutImage(nut), LEVEL, gauge.scale, gauge.shape);
}

static void ExpectAligned(const std::optional<part::Alignment>& alignment, const NutImage& nut)
{
    ASSERT_TRUE(alignment.has_value());
    EXPECT_LT(cv::norm(alignment->pose.center - FindInPicture(alignment->picture, nut, {0.0, 0.0})), 1.0);
    EXPECT_LT(MeasureAngleDifference(alignment->pose.angle, nut.angle, 90.0), 0.2);
}

/** @brief Sizes of images and nuts to find: as large as they fit, and small in a large image. */
class CAlignInImageTest : public testing::TestWithParam<NutImage>
{
};

TEST_P(CAlignInImageTest, shouldFindANutAtAnyPositionAndAngle)
{
    const NutGauge gauge = MakeGauge(GetParam());
    NutImage nut = GetParam();
    // The nut stays 5 pixels of the search picture away from the edges.
    const double reach = NUT_OUTER_RADIUS * nut.scale + 5.0 * nut.size.height / 700.0;
    const cv::Point2d last{nut.size.width - 1 - reach, nut.size.height - 1 - reach};
    nut.angle = 0.0;
    for (const cv::Point2d center : {cv::Point2d{reach, reach}, {last.x, reach + 0.5}, {reach + 0.3, last.y}, {last.x - 0.2, last.y}, (cv::Point2d{reach, reach} * 0.4 + last * 0.6)})
    {
        nut.center = center;
        nut.angle += 22.3;
        ++nut.noiseSeed;
        SCOPED_TRACE(testing::Message() << "center " << center << ", angle " << nut.angle);
        ExpectAligned(AlignNut(nut, gauge), nut);
    }
}

INSTANTIATE_TEST_SUITE_P(Sizes, CAlignInImageTest,
                         testing::Values(NutImage{.size = {700, 700}, .scale = 0.9},
                                         NutImage{.size = {1600, 1200}, .scale = 1.5},
                                         NutImage{.size = {4096, 3000}, .scale = 3.6},
                                         NutImage{.size = {4096, 3000}, .scale = 0.8}),
                         [](const testing::TestParamInfo<NutImage>& info) {
                             return testing::PrintToString(info.param.size.width) + "x" + testing::PrintToString(info.param.size.height) + "scale" + testing::PrintToString(cvRound(info.param.scale * 10));
                         });

TEST(AlignTest, shouldAlignANutWithABrokenOutline)
{
    NutImage nut{.angle = 40.0};
    nut.blackLine = NutLine{.start = {-60.0, -20.0}, .end = {-330.0, 60.0}, .width = 12.0};

    ExpectAligned(AlignNut(nut, MakeGauge({})), nut);
}

TEST(AlignTest, shouldFitTheOtherWingsWhenOneIsBent)
{
    const NutGauge gauge = MakeGauge({});
    for (const double bend : {-20.0, 10.0})
    {
        const NutImage nut{.center = {345.0, 353.0}, .angle = 70.0, .bentWingAngle = bend};

        const std::optional<part::Alignment> alignment = AlignNut(nut, gauge);

        ASSERT_TRUE(alignment.has_value());
        for (const double wing : {135.0, 225.0, 315.0})
        {
            EXPECT_LT(MeasureMiss(alignment->pose, alignment->picture, nut, MakePoint(NUT_OUTER_RADIUS, wing)), 1.0) << "bend " << bend << ", wing " << wing;
        }
    }
}

TEST(AlignTest, shouldAlignANutWithOtherDefectsAndAVariant)
{
    const NutGauge gauge = MakeGauge({});
    const NutImage defective{.angle = 12.0, .stains = {{.center = {250.0, 250.0}, .radius = 30.0}}, .discolorations = {{.center = {-150.0, 30.0}, .radius = 25.0}}};
    const NutImage variant{.angle = 50.0, .subject = NutSubject::VariantNut};

    ExpectAligned(AlignNut(defective, gauge), defective);
    ExpectAligned(AlignNut(variant, gauge), variant);
}

TEST(AlignTest, shouldFindNoPartInAnEmptyImageOrAPiece)
{
    const NutGauge gauge = MakeGauge({});

    EXPECT_FALSE(AlignNut({.subject = NutSubject::Nothing}, gauge).has_value());
    EXPECT_FALSE(AlignNut({.center = {300.0, 349.5}, .angle = 45.0}, gauge).has_value());
    EXPECT_FALSE(AlignNut({.scale = 0.04, .noise = 0.0}, gauge).has_value());
}

TEST(AlignTest, shouldNotTakeAnotherObjectForThePart)
{
    const NutGauge gauge = MakeGauge({});
    const NutGauge gaugeOfSmallNut = MakeGauge({.scale = 0.2});

    EXPECT_FALSE(AlignNut({.subject = NutSubject::OtherObject}, gauge).has_value());
    EXPECT_FALSE(AlignNut({.scale = 0.8}, gauge).has_value());
    // Fills the whole working picture.
    EXPECT_FALSE(AlignNut({.scale = 1.1, .subject = NutSubject::OtherObject}, gaugeOfSmallNut).has_value());
}

TEST(AlignTest, shouldAcceptAPartThatJustCoversEnoughOfTheReference)
{
    const NutGauge gauge = MakeGauge({});

    // A smaller nut covers the square of its scale: 85% and 90% of the reference.
    EXPECT_FALSE(AlignNut({.scale = 0.92}, gauge).has_value());
    EXPECT_TRUE(AlignNut({.scale = 0.95}, gauge).has_value());
}

TEST(AlignTest, shouldAlwaysGiveTheSameResultForTheSameImage)
{
    const NutGauge gauge = MakeGauge({});
    const cv::Mat image = DrawNutImage({.angle = 33.0});
    const part::Alignment first = part::Align(image, LEVEL, gauge.scale, gauge.shape).value();

    for (int iTime = 0; iTime < 5; ++iTime)
    {
        const part::Alignment again = part::Align(image, LEVEL, gauge.scale, gauge.shape).value();

        EXPECT_EQ(again.pose.center, first.pose.center);
        EXPECT_EQ(again.pose.angle, first.pose.angle);
        EXPECT_EQ(cv::norm(again.picture.pixels, first.picture.pixels, cv::NORM_INF), 0.0);
    }
}

TEST(FindImagePositionTest, shouldUndoTheCutTheScaleAndTheTurn)
{
    const NutImage nut{.size = {1600, 1200}, .center = {800.0, 600.0}, .angle = 30.0, .scale = 1.4};
    const part::Alignment alignment{.picture = CutOut(nut), .pose = {}};
    const part::Alignment posed{.picture = alignment.picture, .pose = {.center = FindInPicture(alignment.picture, nut, {0.0, 0.0}), .angle = 30.0}};

    for (const cv::Point2d point : {cv::Point2d{0.0, 0.0}, {200.0, -50.0}, {-120.0, 300.0}})
    {
        const cv::Point2d position = part::FindImagePosition(posed, cv::Point2d{349.5, 349.5} + point);

        EXPECT_LT(cv::norm(position - FindInImage(nut, point)), 1e-6) << "point " << point;
    }
}

TEST(NutImageTest, shouldDrawTheSameImageForTheSameSettings)
{
    const NutImage nut{.angle = 12.0, .noise = 4.0};

    EXPECT_EQ(cv::norm(DrawNutImage(nut), DrawNutImage(nut), cv::NORM_INF), 0.0);
}

TEST(NutImageTest, shouldDrawBrightWingsAndADarkHoleWhereTheNutIs)
{
    const NutImage nut{.size = {1600, 1200}, .center = {500.0, 640.0}, .angle = 30.0, .scale = 1.5, .noise = 0.0};

    const cv::Mat image = DrawNutImage(nut);

    EXPECT_EQ(image.size(), nut.size);
    EXPECT_EQ(image.type(), CV_8UC3);
    EXPECT_LT(GetGrayAt(image, nut, {0.0, 0.0}), 40.0);
    for (const double wing : {45.0, 135.0, 225.0, 315.0})
    {
        EXPECT_GT(GetGrayAt(image, nut, MakePoint(295.0, wing)), 100.0);
        EXPECT_LT(GetGrayAt(image, nut, MakePoint(315.0, wing)), 40.0);
        EXPECT_LT(GetGrayAt(image, nut, MakePoint(295.0, wing + 45.0)), 40.0);
    }
}

TEST(NutImageTest, shouldChangeOnlyTheNoiseWithTheSeed)
{
    const cv::Mat quiet = DrawNutImage({.noise = 0.0});
    cv::Mat difference;
    cv::subtract(DrawNutImage({.noise = 3.0, .noiseSeed = 2}), quiet, difference, cv::noArray(), CV_32F);
    cv::Scalar mean;
    cv::Scalar deviation;
    cv::meanStdDev(difference, mean, deviation);

    EXPECT_NEAR(mean[0], 0.0, 0.1);
    EXPECT_NEAR(deviation[0], 3.0, 0.2);
    EXPECT_GT(cv::norm(DrawNutImage({.noiseSeed = 1}), DrawNutImage({.noiseSeed = 2}), cv::NORM_INF), 0.0);
}

TEST(NutImageTest, shouldDrawDefectsWhereAsked)
{
    NutImage nut{.center = {360.0, 340.0}, .angle = 25.0, .noise = 0.0};
    const cv::Point2d stain = MakePoint(160.0, 10.0);
    const cv::Point2d discoloration = MakePoint(160.0, 100.0);
    const cv::Point2d line = MakePoint(160.0, 180.0);
    const cv::Mat normal = DrawNutImage(nut);

    nut.stains = {{.center = stain, .radius = 12.0}};
    nut.discolorations = {{.center = discoloration, .radius = 12.0}};
    nut.blackLine = NutLine{.start = MakePoint(90.0, 180.0), .end = MakePoint(320.0, 180.0), .width = 8.0};
    const cv::Mat defective = DrawNutImage(nut);

    EXPECT_LT(GetGrayAt(defective, nut, stain), 0.8 * GetGrayAt(normal, nut, stain));
    EXPECT_GT(GetGrayAt(defective, nut, stain), 70.0);
    EXPECT_LT(GetGrayAt(defective, nut, line), 20.0);
    const cv::Point2d position = FindInImage(nut, discoloration);
    const cv::Vec3b& before = normal.at<cv::Vec3b>(cvRound(position.y), cvRound(position.x));
    const cv::Vec3b& after = defective.at<cv::Vec3b>(cvRound(position.y), cvRound(position.x));
    EXPECT_LT(after[1], before[1]);
    EXPECT_NEAR(GetGrayAt(defective, nut, discoloration), GetGrayAt(normal, nut, discoloration), 10.0);
}

TEST(NutImageTest, shouldChangeOneWingOfABentNutAndOfAVariant)
{
    const NutImage bent{.noise = 0.0, .bentWingAngle = 12.0};
    const NutImage variant{.subject = NutSubject::VariantNut, .noise = 0.0};

    for (const double wing : {135.0, 225.0, 315.0})
    {
        EXPECT_GT(GetGrayAt(DrawNutImage(bent), bent, MakePoint(295.0, wing)), 100.0);
        EXPECT_GT(GetGrayAt(DrawNutImage(variant), variant, MakePoint(295.0, wing)), 100.0);
    }
    EXPECT_LT(GetGrayAt(DrawNutImage(bent), bent, MakePoint(290.0, 36.0)), 40.0);
    EXPECT_GT(GetGrayAt(DrawNutImage(bent), bent, MakePoint(290.0, 58.0)), 100.0);
    EXPECT_LT(GetGrayAt(DrawNutImage(variant), variant, MakePoint(295.0, 45.0)), 40.0);
}

TEST(NutImageTest, shouldDrawOtherSubjects)
{
    const NutImage nothing{.subject = NutSubject::Nothing, .noise = 0.0};
    const NutImage bar{.subject = NutSubject::OtherObject, .noise = 0.0};

    EXPECT_LT(cv::norm(DrawNutImage(nothing), cv::NORM_INF), 40.0);
    EXPECT_GT(GetGrayAt(DrawNutImage(bar), bar, {0.0, 0.0}), 100.0);
}
