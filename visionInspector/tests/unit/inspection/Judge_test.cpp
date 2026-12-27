#include "Judge.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <optional>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "Comparison.h"
#include "InspectionResult.h"
#include "NutImage.h"
#include "NutReference.h"
#include "PartGeometry.h"
#include "Reference.h"
#include "SampleReference.h"
#include "Sensitivity.h"

// A point of the nut between its bevel and its edge, with room for a spot around it.
static const cv::Point2d ON_BODY{155.0, 0.0};
static const cv::Point2d ON_BODY_OPPOSITE{-110.0, 110.0};

static std::vector<CSensitivity> GetEverySensitivity()
{
    std::vector<CSensitivity> sensitivities;
    for (int iLevel = CSensitivity::LOWEST; iLevel <= CSensitivity::HIGHEST; ++iLevel)
    {
        sensitivities.push_back(CSensitivity::FromLevel(iLevel).value());
    }
    return sensitivities;
}

static CInspectionResult JudgeNut(const NutImage& nut, const CReference& reference, CSensitivity sensitivity = {})
{
    return inspection::Judge(DrawNutImage(nut), &reference, sensitivity);
}

/** @brief Measure the area inside an outline, in pixels of the image. */
static double MeasureArea(const std::vector<cv::Point2f>& outline)
{
    double doubled = 0.0;
    for (size_t index = 0; index < outline.size(); ++index)
    {
        doubled += cv::Point2d{outline[index]}.cross(outline[(index + 1) % outline.size()]);
    }
    return std::abs(doubled) / 2.0;
}

/** @brief Find the middle of the area inside an outline, in pixels of the image. */
static cv::Point2d FindMiddle(const std::vector<cv::Point2f>& outline)
{
    // Measured from a corner, because the numbers would be large and nearly equal otherwise.
    const cv::Point2d origin{outline.front()};
    cv::Point2d sum;
    double doubled = 0.0;
    for (size_t index = 0; index + 1 < outline.size(); ++index)
    {
        const cv::Point2d from = cv::Point2d{outline[index]} - origin;
        const cv::Point2d to = cv::Point2d{outline[index + 1]} - origin;
        sum += from.cross(to) * (from + to);
        doubled += from.cross(to);
    }
    return origin + sum / (3.0 * doubled);
}

/** @brief Tell whether an outline goes around a position of the image. */
static bool Encloses(const std::vector<cv::Point2f>& outline, cv::Point2d position)
{
    double turn = 0.0;
    for (size_t index = 0; index < outline.size(); ++index)
    {
        const cv::Point2d from = cv::Point2d{outline[index]} - position;
        const cv::Point2d to = cv::Point2d{outline[(index + 1) % outline.size()]} - position;
        turn += std::atan2(from.cross(to), from.dot(to));
    }
    return std::abs(turn) > std::numbers::pi;
}

TEST(JudgeTest, shouldCallAnImageUnreadableEvenWithoutAReference)
{
    const CReference reference = MakeSampleReference("nut");

    EXPECT_EQ(inspection::Judge(std::nullopt, &reference, {}), CInspectionResult::Unreadable());
    EXPECT_EQ(inspection::Judge(std::nullopt, nullptr, {}), CInspectionResult::Unreadable());
}

TEST(JudgeTest, shouldNotJudgeWithoutAReference)
{
    const cv::Size size{640, 480};

    EXPECT_EQ(inspection::Judge(cv::Mat{size, CV_8UC3, cv::Scalar::all(20)}, nullptr, {}), CInspectionResult::NotJudged(NotJudgedReason::NoReference, size));
}

TEST(JudgeTest, shouldNotJudgeAnImageOfAnotherSizeAtAnySensitivity)
{
    const CReference reference = MakeSampleReference("nut");
    const int iWidth = reference.GetData().iImageWidth;
    const int iHeight = reference.GetData().iImageHeight;

    // The images are empty too, but their size comes first.
    for (const cv::Size size : {cv::Size{iWidth + 1, iHeight}, cv::Size{iWidth, iHeight - 1}})
    {
        for (const CSensitivity sensitivity : GetEverySensitivity())
        {
            const CInspectionResult result = inspection::Judge(cv::Mat{size, CV_8UC3, cv::Scalar::all(20)}, &reference, sensitivity);
            EXPECT_EQ(result, CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, size));
        }
    }
}

TEST(JudgeTest, shouldNotJudgeAnImageWithoutAWholePartAtAnySensitivity)
{
    const CReference reference = MakeNutReference();
    NutImage empty = DescribeNut();
    empty.subject = NutSubject::Nothing;
    NutImage otherObject = DescribeNut();
    otherObject.subject = NutSubject::OtherObject;
    NutImage cutNut = DescribeNut();
    cutNut.center.x = 150.0;

    for (const NutImage& nut : {empty, otherObject, cutNut})
    {
        for (const CSensitivity sensitivity : GetEverySensitivity())
        {
            EXPECT_EQ(JudgeNut(nut, reference, sensitivity), CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, nut.size));
        }
    }
}

TEST(JudgeTest, shouldFindNoDefectOnANormalNut)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNut();
    for (const double angle : {0.0, 20.0, 65.0, 200.0})
    {
        nut.angle = angle;
        nut.center.x += 10.0;
        ++nut.noiseSeed;
        EXPECT_EQ(JudgeNut(nut, reference), CInspectionResult::Ok(nut.size)) << angle;
    }
}

TEST(JudgeTest, shouldFindEveryStainWhereItIsInTheImage)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNut();
    nut.center += cv::Point2d{-25.0, 15.0};
    nut.angle = 30.0;
    nut.stains = {{.center = ON_BODY_OPPOSITE, .radius = 12.0}, {.center = ON_BODY, .radius = 25.0}};

    const CInspectionResult result = JudgeNut(nut, reference);

    ASSERT_EQ(result.GetVerdict(), Verdict::Ng);
    EXPECT_EQ(result.GetImageSize(), nut.size);
    ASSERT_EQ(result.GetRegions().size(), 2U);
    // The larger one comes first.
    for (size_t index = 0; index < 2; ++index)
    {
        const std::vector<cv::Point2f>& outline = result.GetRegions()[index].outline;
        const cv::Point2d center = FindInImage(nut, index == 0 ? ON_BODY : ON_BODY_OPPOSITE);
        EXPECT_TRUE(Encloses(outline, center));
        EXPECT_LT(cv::norm(FindMiddle(outline) - center), 0.4);
    }
}

TEST(JudgeTest, shouldMeasureTheAreaInPixelsOfTheImage)
{
    std::vector<int> areas;
    for (const int iMagnification : {1, 2})
    {
        const CReference reference = MakeNutReference(iMagnification);
        NutImage nut = DescribeNut(iMagnification);
        nut.stains = {{.center = ON_BODY, .radius = 25.0}};
        const CInspectionResult result = JudgeNut(nut, reference);
        ASSERT_EQ(result.GetRegions().size(), 1U);
        const DefectRegion& region = result.GetRegions()[0];
        // The outline cuts across the corners between two cells, so it holds a little more than the cells.
        EXPECT_NEAR(region.iArea, MeasureArea(region.outline), 0.05 * region.iArea);
        areas.push_back(region.iArea);
    }

    EXPECT_NEAR(areas[1], 4.0 * areas[0], 0.1 * 4.0 * areas[0]);
}

/** @brief Draw a nut on a background that also has bright things, such as the ends of other parts. */
static cv::Mat DrawNutAmong(const std::vector<cv::Rect>& brightThings, const NutImage& nut)
{
    cv::Mat image = DrawNutImage(nut);
    for (const cv::Rect& thing : brightThings)
    {
        image(thing).setTo(cv::Scalar::all(170.0));
    }
    return image;
}

/** @brief Count the pixels of the image that an outline goes around. */
static int CountPixels(const std::vector<cv::Point2f>& outline, cv::Size imageSize)
{
    int iCount = 0;
    for (int y = 0; y < imageSize.height; ++y)
    {
        // An outline goes around few pixels, so most rows are passed over quickly.
        const auto isAbove = [y](const cv::Point2f& corner) { return corner.y <= static_cast<float>(y); };
        if (std::ranges::all_of(outline, isAbove) || std::ranges::none_of(outline, isAbove))
        {
            continue;
        }
        for (int x = 0; x < imageSize.width; ++x)
        {
            iCount += Encloses(outline, cv::Point2d(x, y)) ? 1 : 0;
        }
    }
    return iCount;
}

/** @brief A nut so close to an edge of the image that its compared surroundings reach beyond it, and a bright thing at that edge. */
struct EdgeCase
{
    cv::Point2d center; ///< Center of the nut
    cv::Rect thing;     ///< Bright thing, 8 pixels wide
};

TEST(JudgeTest, shouldNotCountWhatIsBeyondAnyEdgeOfTheImage)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNut();
    const std::vector<EdgeCase> cases{
        {.center = {290.0, 349.5}, .thing = {0, 300, 8, 100}},
        {.center = {409.0, 349.5}, .thing = {692, 300, 8, 100}},
        {.center = {349.5, 290.0}, .thing = {300, 0, 100, 8}},
        {.center = {349.5, 409.0}, .thing = {300, 692, 100, 8}}};
    // The edge pixels end half a pixel beyond their middles, and a corner of a cell may lie a little farther out.
    const cv::Rect2d inImage{-0.7, -0.7, nut.size.width + 0.4, nut.size.height + 0.4};
    for (const EdgeCase& edge : cases)
    {
        nut.center = edge.center;
        const CInspectionResult result = inspection::Judge(DrawNutAmong({edge.thing}, nut), &reference, {});

        ASSERT_EQ(result.GetRegions().size(), 1U) << edge.thing;
        const DefectRegion& region = result.GetRegions()[0];
        EXPECT_TRUE(Encloses(region.outline, (edge.thing.tl() + edge.thing.br()) / 2)) << edge.thing;
        for (const cv::Point2f& corner : region.outline)
        {
            EXPECT_TRUE(inImage.contains(corner)) << corner << " at " << edge.thing;
        }
        const int iPixels = CountPixels(region.outline, nut.size);
        EXPECT_NEAR(region.iArea, iPixels, 0.1 * iPixels) << edge.thing;
    }
}

TEST(JudgeTest, shouldFindDefectsOnlyWhereTheImageShowsSomethingAroundATurnedNut)
{
    const CReference reference = MakeNutReference();
    // The compared surroundings are a square that turns with the nut, and its corners are farther away than these things.
    const std::vector<cv::Rect> things{{28, 340, 10, 20}, {662, 340, 10, 20}, {340, 28, 20, 10}, {340, 662, 20, 10}};
    NutImage nut = DescribeNut();
    size_t foundCount = 0;
    for (const double angle : {0.0, 15.0, 30.0, 45.0, 60.0, 75.0})
    {
        nut.angle = angle;
        const CInspectionResult result = inspection::Judge(DrawNutAmong(things, nut), &reference, {});
        foundCount += result.GetRegions().size();
        for (const DefectRegion& region : result.GetRegions())
        {
            for (const cv::Point2f& corner : region.outline)
            {
                // The blur widens a defect by a few pixels.
                const cv::Rect2f around{corner - cv::Point2f{10.0F, 10.0F}, cv::Size2f{20.0F, 20.0F}};
                EXPECT_TRUE(std::ranges::any_of(things, [&](const cv::Rect2f& thing) { return (thing & around).area() > 0.0F; })) << corner << " at " << angle;
            }
        }
    }

    // Whichever way the reference is turned, the nut is turned far from it at some of the angles.
    EXPECT_GE(foundCount, 4U);
}

/** @brief Make a reference whose limits are a multiple of those of another one. */
static CReference ScaleLimits(const CReference& reference, double factor)
{
    ReferenceData data = reference.GetData();
    for (double& limit : data.limits)
    {
        limit *= factor;
    }
    return CReference::Create(data).value();
}

/** @brief Multiples of the limits of a reference, between which the number of defects of an image changes. */
struct LimitFactors
{
    double enough = 1.0; ///< Gives at least as many defects as wanted
    double tooFew = 1.0; ///< Gives fewer
};

/** @brief Judge an image by limits that give at least `count` defects, as close as possible to limits that give fewer. */
static CInspectionResult JudgeAtTheChange(const cv::Mat& image, const CReference& reference, LimitFactors factors, size_t count)
{
    const auto judge = [&](double factor) {
        const CReference changed = ScaleLimits(reference, factor);
        return inspection::Judge(image, &changed, {});
    };
    for (int iRound = 0; iRound < 30; ++iRound)
    {
        const double middle = std::sqrt(factors.enough * factors.tooFew);
        (judge(middle).GetRegions().size() >= count ? factors.enough : factors.tooFew) = middle;
    }
    return judge(factors.enough);
}

TEST(JudgeTest, shouldDrawTheOutlineAlongTheEdgesOfTheCells)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNut();
    nut.angle = 20.0;
    nut.stains = {{.center = ON_BODY, .radius = 4.0}};

    const CInspectionResult result = JudgeAtTheChange(DrawNutImage(nut), reference, {.enough = 1.0, .tooFew = 1000.0}, 1);

    // A cell is a square of two pixels in the picture that has the scale of the reference.
    const double side = 2.0 / reference.GetData().scale;
    ASSERT_EQ(result.GetRegions().size(), 1U);
    const DefectRegion& region = result.GetRegions()[0];
    EXPECT_EQ(region.iArea, cvRound(side * side));
    ASSERT_EQ(region.outline.size(), 4U);
    EXPECT_NEAR(MeasureArea(region.outline), side * side, 0.01);
    for (size_t index = 0; index < 4; ++index)
    {
        EXPECT_NEAR(cv::norm(region.outline[index] - region.outline[(index + 1) % 4]), side, 0.01);
    }
    // The stain differs most in its middle, which may be anywhere in the cell.
    EXPECT_LT(cv::norm(FindMiddle(region.outline) - FindInImage(nut, ON_BODY)), side);
}

TEST(JudgeTest, shouldTakeCellsThatTouchAtACornerAsOneDefect)
{
    const CReference reference = MakeNutReference();
    const double side = 2.0 / reference.GetData().scale;
    // The spots are close enough to join when the limits are low.
    for (const cv::Point2d half : {cv::Point2d{7.0, 7.0}, cv::Point2d{2.5, 9.5}, cv::Point2d{-5.0, 8.5}})
    {
        NutImage nut = DescribeNut();
        nut.stains = {{.center = ON_BODY - half, .radius = 6.0}, {.center = ON_BODY + half, .radius = 6.0}};

        const CInspectionResult result = JudgeAtTheChange(DrawNutImage(nut), reference, {.enough = 9.0, .tooFew = 0.5}, 2);

        // Just before they join, there is still a cell between them.
        ASSERT_EQ(result.GetRegions().size(), 2U);
        for (const cv::Point2f& corner : result.GetRegions()[0].outline)
        {
            for (const cv::Point2f& other : result.GetRegions()[1].outline)
            {
                EXPECT_GT(cv::norm(corner - other), 0.9 * side);
            }
        }
    }
}

TEST(JudgeTest, shouldHoldEveryRuleAgainstItsOwnLimit)
{
    const CReference reference = MakeNutReference();
    NutImage stained = DescribeNut();
    stained.stains = {{.center = ON_BODY, .radius = 10.0}};
    NutImage discolored = DescribeNut();
    discolored.discolorations = {{.center = ON_BODY, .radius = 10.0}};
    const CReference withoutRules = ScaleLimits(reference, 1000.0);
    EXPECT_EQ(JudgeNut(stained, withoutRules).GetVerdict(), Verdict::Ok);
    EXPECT_EQ(JudgeNut(discolored, withoutRules).GetVerdict(), Verdict::Ok);

    // A stain is darker, and a discoloration has less green for the red and for the blue.
    const std::vector<NutImage> nuts{stained, discolored, discolored};
    for (size_t rule = 0; rule < nuts.size(); ++rule)
    {
        ReferenceData data = withoutRules.GetData();
        data.limits.at(rule) = reference.GetData().limits.at(rule);
        const CReference withOneRule = CReference::Create(data).value();
        EXPECT_EQ(JudgeNut(nuts[rule], withOneRule).GetVerdict(), Verdict::Ng) << rule;
        EXPECT_EQ(JudgeNut(DescribeNut(), withOneRule).GetVerdict(), Verdict::Ok) << rule;
    }
}

TEST(JudgeTest, shouldStayNgWhenTheSensitivityRises)
{
    const CReference reference = MakeNutReference();
    size_t changedCount = 0;
    for (int iTenths = 12; iTenths <= 28; iTenths += 4)
    {
        for (const bool bStain : {true, false})
        {
            NutImage nut = DescribeNutOfOtherShape();
            (bStain ? nut.stains : nut.discolorations) = {{.center = ON_BODY, .radius = iTenths / 10.0}};
            const cv::Mat image = DrawNutImage(nut);
            std::vector<bool> isNg;
            for (const CSensitivity sensitivity : GetEverySensitivity())
            {
                isNg.push_back(inspection::Judge(image, &reference, sensitivity).GetVerdict() == Verdict::Ng);
            }
            EXPECT_TRUE(std::ranges::is_sorted(isNg)) << "radius " << iTenths / 10.0 << (bStain ? " stain" : " discoloration");
            changedCount += isNg.front() == isNg.back() ? 0 : 1;
        }
    }

    // The spots are from faint to clear, so the verdict of some depends on the sensitivity.
    EXPECT_GT(changedCount, 0U);
}

/** @brief Measure the values of a nut that lies as the reference does. */
static cv::Mat MeasureNut(const NutImage& nut, const CReference& reference)
{
    const ReferenceData& data = reference.GetData();
    const part::Alignment alignment = part::Align(DrawNutImage(nut), data.iLevel, data.scale, reference.GetShape()).value();
    const cv::Mat upright = part::MakeUpright(alignment.picture.pixels, alignment.pose);
    return comparison::SubtractMedianRatios(comparison::MeasureValues(upright), reference.GetInside());
}

/** @brief Describe a nut that is darker in one place, and has less green there. */
static NutImage DescribeDarkNut()
{
    NutImage nut = DescribeNut();
    nut.stains = {{.center = ON_BODY, .radius = 24.0}};
    nut.discolorations = {{.center = ON_BODY, .radius = 8.0}};
    return nut;
}

/**
 * @brief Make a reference that knows a nut which is even darker where the one from `DescribeDarkNut` is dark.
 * @param reference Reference to take the usual shape from.
 * @param darkness How much the dark nut differs from the usual one in lightness, as a multiple of the limit.
 */
static CReference KnowDarkerNut(const CReference& reference, double darkness)
{
    NutImage darker = DescribeDarkNut();
    darker.stains.push_back(darker.stains.front());
    ReferenceData data = reference.GetData();
    data.limits[0] = comparison::GetScore(reference.GetComparison().Compare(MeasureNut(DescribeDarkNut(), reference))[0]) / darkness;
    cv::extractChannel(MeasureNut(darker, reference), data.otherShapes.at(0), 0);
    return CReference::Create(data).value();
}

TEST(JudgeTest, shouldAcceptANutBetweenTwoShapesAtEverySensitivity)
{
    const CReference reference = KnowDarkerNut(MakeNutReference(), 1.0);

    // By its lightness alone, it belongs to the usual shape too when the sensitivity is low, and its color is a defect there.
    for (const CSensitivity sensitivity : GetEverySensitivity())
    {
        EXPECT_EQ(JudgeNut(DescribeDarkNut(), reference, sensitivity).GetVerdict(), Verdict::Ok) << sensitivity.GetLevel();
    }
}

TEST(JudgeTest, shouldShowTheDefectsByTheUsualShapeWhenTheLightnessFitsIt)
{
    const CReference reference = KnowDarkerNut(MakeNutReference(), 0.7);
    NutImage nut = DescribeDarkNut();
    nut.discolorations.push_back({.center = ON_BODY_OPPOSITE, .radius = 20.0});

    const CInspectionResult result = JudgeNut(nut, reference);

    // The other shape would leave out the place where it is darker.
    ASSERT_EQ(result.GetRegions().size(), 2U);
    EXPECT_TRUE(Encloses(result.GetRegions()[0].outline, FindInImage(nut, ON_BODY_OPPOSITE)));
    EXPECT_TRUE(Encloses(result.GetRegions()[1].outline, FindInImage(nut, ON_BODY)));
}

TEST(JudgeTest, shouldAcceptANormalNutOfAnotherShapeInEveryPosition)
{
    const CReference reference = MakeNutReference();
    ReferenceData data = reference.GetData();
    data.otherShapes.clear();
    const CReference withoutOtherShape = CReference::Create(data).value();
    NutImage nut = DescribeNutOfOtherShape();
    for (const double angle : {10.0, 100.0, 190.0, 280.0})
    {
        nut.angle = angle;
        EXPECT_EQ(JudgeNut(nut, reference), CInspectionResult::Ok(nut.size)) << angle;
        EXPECT_EQ(JudgeNut(nut, withoutOtherShape).GetVerdict(), Verdict::Ng) << angle;
    }
}

TEST(JudgeTest, shouldNotLookForTheShapeBeyondTheEdgeOfTheImage)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNutOfOtherShape();
    nut.center.x = 290.0;
    nut.noise = 1.0;
    cv::Mat image = DrawNutImage(nut);
    // Too faint to be a defect by itself, but not when it is repeated beyond the edge.
    image.col(0).setTo(cv::Scalar::all(27.0));

    EXPECT_EQ(inspection::Judge(image, &reference, {}), CInspectionResult::Ok(nut.size));
}

TEST(JudgeTest, shouldFindADefectOnANormalNutOfAnotherShape)
{
    const CReference reference = MakeNutReference();
    NutImage stained = DescribeNutOfOtherShape();
    stained.stains = {{.center = ON_BODY_OPPOSITE, .radius = 20.0}};
    NutImage discolored = DescribeNutOfOtherShape();
    discolored.discolorations = {{.center = ON_BODY_OPPOSITE, .radius = 20.0}};
    for (const double angle : {10.0, 100.0, 190.0, 280.0})
    {
        stained.angle = angle;
        const CInspectionResult result = JudgeNut(stained, reference);
        EXPECT_TRUE(std::ranges::any_of(result.GetRegions(), [&](const DefectRegion& region) { return Encloses(region.outline, FindInImage(stained, ON_BODY_OPPOSITE)); })) << angle;

        // The spot is as bright as the nut, so the shape is still a normal one and only the spot is marked.
        discolored.angle = angle;
        const CInspectionResult colorResult = JudgeNut(discolored, reference);
        ASSERT_EQ(colorResult.GetRegions().size(), 1U) << angle;
        EXPECT_TRUE(Encloses(colorResult.GetRegions()[0].outline, FindInImage(discolored, ON_BODY_OPPOSITE))) << angle;
    }
}

TEST(JudgeTest, shouldMarkOnlyTheBentWingOfABentNut)
{
    const CReference reference = MakeNutReference();
    NutImage nut = DescribeNut();
    nut.bentWingAngle = -12.0;

    const CInspectionResult result = JudgeNut(nut, reference);

    // The bent wing is the one at the lower right.
    ASSERT_EQ(result.GetVerdict(), Verdict::Ng);
    for (const DefectRegion& region : result.GetRegions())
    {
        for (const cv::Point2f& corner : region.outline)
        {
            EXPECT_GT(corner.x, nut.center.x);
            EXPECT_GT(corner.y, nut.center.y);
        }
    }
}

TEST(JudgeTest, shouldGiveTheSameResultsToSeveralThreads)
{
    const CReference reference = MakeNutReference();
    NutImage stained = DescribeNut();
    stained.stains = {{.center = ON_BODY, .radius = 20.0}, {.center = ON_BODY_OPPOSITE, .radius = 10.0}};
    NutImage otherShape = DescribeNutOfOtherShape();
    otherShape.discolorations = {{.center = ON_BODY, .radius = 10.0}};
    NutImage empty = DescribeNut();
    empty.subject = NutSubject::Nothing;
    const std::vector<cv::Mat> images{DrawNutImage(DescribeNut()), DrawNutImage(stained), DrawNutImage(otherShape), DrawNutImage(empty)};
    const auto judgeAll = [&] {
        std::vector<CInspectionResult> results;
        for (const cv::Mat& image : images)
        {
            results.push_back(inspection::Judge(image, &reference, {}));
        }
        return results;
    };
    const std::vector<CInspectionResult> expected = judgeAll();

    std::vector<std::vector<CInspectionResult>> results(8);
    {
        std::vector<std::jthread> threads;
        for (std::vector<CInspectionResult>& ownResults : results)
        {
            threads.emplace_back([&judgeAll, &ownResults] {
                for (int iRound = 0; iRound < 10; ++iRound)
                {
                    std::ranges::copy(judgeAll(), std::back_inserter(ownResults));
                }
            });
        }
    }

    for (const std::vector<CInspectionResult>& ownResults : results)
    {
        ASSERT_EQ(ownResults.size(), 10 * expected.size());
        for (size_t index = 0; index < ownResults.size(); ++index)
        {
            EXPECT_EQ(ownResults[index], expected[index % expected.size()]);
        }
    }
}
