#include "Summary.h"

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "InspectionItem.h"
#include "InspectionResult.h"

using testing::AllOf;
using testing::Field;
using testing::Optional;

static const cv::Size IMAGE_SIZE{700, 700};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult NG = CInspectionResult::Ng(IMAGE_SIZE, {DefectRegion{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12}});
static const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
static const CInspectionResult SIZE_DIFFERS = CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE);
static const CInspectionResult PART_NOT_FOUND = CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

static InspectionItem MakeItem(std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    return InspectionItem{.file = "/images/001.png", .sName = "001.png", .truth = truth, .capturedAt = std::nullopt, .result = std::move(result)};
}

static auto IsRate(size_t count, size_t total)
{
    return Optional(AllOf(Field(&Rate::count, count), Field(&Rate::total, total)));
}

TEST(SummaryTest, shouldBeEmptyForAnEmptyList)
{
    const Summary summary = Summarize({});

    EXPECT_EQ(summary.imageCount, 0U);
    EXPECT_EQ(summary.inspectedCount, 0U);
    EXPECT_FALSE(summary.caught.has_value());
    EXPECT_FALSE(summary.falseAlarm.has_value());
}

TEST(SummaryTest, shouldCountTheImagesOfEachVerdict)
{
    const std::vector<InspectionItem> items{
        MakeItem(std::nullopt, OK),
        MakeItem(Truth::Good, OK),
        MakeItem(Truth::Defect, OK),
        MakeItem(std::nullopt, OK),
        MakeItem(std::nullopt, NG),
        MakeItem(Truth::Defect, NG),
        MakeItem(Truth::Good, NG),
        MakeItem(std::nullopt, SIZE_DIFFERS),
        MakeItem(Truth::Good, PART_NOT_FOUND),
        MakeItem(Truth::Defect, UNREADABLE),
        MakeItem(Truth::Good, std::nullopt),
        MakeItem(std::nullopt, std::nullopt)};

    const Summary summary = Summarize(items);

    EXPECT_EQ(summary.imageCount, 12U);
    EXPECT_EQ(summary.inspectedCount, 10U);
    EXPECT_EQ(summary.okCount, 4U);
    EXPECT_EQ(summary.ngCount, 3U);
    EXPECT_EQ(summary.notJudgedCount, 2U);
    EXPECT_EQ(summary.unreadableCount, 1U);
}

TEST(SummaryTest, shouldDivideTheCaughtDefectsByTheDefectsThatCouldBeRead)
{
    const std::vector<InspectionItem> items{
        MakeItem(Truth::Defect, NG),
        MakeItem(Truth::Defect, NG),
        MakeItem(Truth::Defect, OK),
        MakeItem(Truth::Defect, SIZE_DIFFERS),
        MakeItem(Truth::Defect, PART_NOT_FOUND),
        MakeItem(Truth::Defect, UNREADABLE),
        MakeItem(Truth::Defect, std::nullopt),
        MakeItem(std::nullopt, NG)};

    const Summary summary = Summarize(items);

    EXPECT_THAT(summary.caught, IsRate(2, 5));
    EXPECT_FALSE(summary.falseAlarm.has_value());
}

TEST(SummaryTest, shouldDivideTheFalseAlarmsByTheGoodPartsThatCouldBeRead)
{
    const std::vector<InspectionItem> items{
        MakeItem(Truth::Good, NG),
        MakeItem(Truth::Good, OK),
        MakeItem(Truth::Good, OK),
        MakeItem(Truth::Good, SIZE_DIFFERS),
        MakeItem(Truth::Good, PART_NOT_FOUND),
        MakeItem(Truth::Good, UNREADABLE),
        MakeItem(Truth::Good, std::nullopt),
        MakeItem(std::nullopt, NG)};

    const Summary summary = Summarize(items);

    EXPECT_THAT(summary.falseAlarm, IsRate(1, 5));
    EXPECT_FALSE(summary.caught.has_value());
}

TEST(SummaryTest, shouldKeepTheTwoRatesApart)
{
    const std::vector<InspectionItem> items{
        MakeItem(Truth::Defect, NG),
        MakeItem(Truth::Defect, NG),
        MakeItem(Truth::Defect, OK),
        MakeItem(Truth::Good, NG),
        MakeItem(Truth::Good, OK)};

    const Summary summary = Summarize(items);

    EXPECT_THAT(summary.caught, IsRate(2, 3));
    EXPECT_THAT(summary.falseAlarm, IsRate(1, 2));
}

TEST(SummaryTest, shouldHaveARateOfZeroWhenNoImageIsNg)
{
    const Summary summary = Summarize(std::vector{MakeItem(Truth::Defect, PART_NOT_FOUND), MakeItem(Truth::Good, OK)});

    EXPECT_THAT(summary.caught, IsRate(0, 1));
    EXPECT_THAT(summary.falseAlarm, IsRate(0, 1));
}

TEST(SummaryTest, shouldHaveNoRatesWithoutImagesToDivideBy)
{
    const std::vector<InspectionItem> items{
        MakeItem(Truth::Defect, UNREADABLE),
        MakeItem(Truth::Good, UNREADABLE),
        MakeItem(Truth::Defect, std::nullopt),
        MakeItem(Truth::Good, std::nullopt)};

    const Summary summary = Summarize(items);

    EXPECT_FALSE(summary.caught.has_value());
    EXPECT_FALSE(summary.falseAlarm.has_value());
}

TEST(SummaryTest, shouldHaveNoRatesWhenInspectedWithoutAReference)
{
    const std::vector<InspectionItem> items{
        MakeItem(Truth::Defect, NO_REFERENCE),
        MakeItem(Truth::Good, NO_REFERENCE),
        MakeItem(Truth::Defect, UNREADABLE),
        MakeItem(Truth::Good, std::nullopt)};

    const Summary summary = Summarize(items);

    EXPECT_EQ(summary.notJudgedCount, 2U);
    EXPECT_FALSE(summary.caught.has_value());
    EXPECT_FALSE(summary.falseAlarm.has_value());
}

TEST(SummaryTest, shouldOnlyCountVerdictsWhenTheTruthIsUnknown)
{
    const Summary summary = Summarize(std::vector{MakeItem(std::nullopt, OK), MakeItem(std::nullopt, NG), MakeItem(std::nullopt, NG)});

    EXPECT_EQ(summary.okCount, 1U);
    EXPECT_EQ(summary.ngCount, 2U);
    EXPECT_FALSE(summary.caught.has_value());
    EXPECT_FALSE(summary.falseAlarm.has_value());
}

TEST(SummaryCounterTest, shouldForgetARemovedLine)
{
    CSummaryCounter counter;
    counter.Add(MakeItem(Truth::Defect, NG));
    counter.Add(MakeItem(Truth::Defect, NO_REFERENCE));

    counter.Remove(MakeItem(Truth::Defect, NO_REFERENCE));

    const Summary summary = counter.GetSummary();
    EXPECT_EQ(summary.imageCount, 1U);
    EXPECT_EQ(summary.notJudgedCount, 0U);
    EXPECT_THAT(summary.caught, IsRate(1, 1));
}

TEST(SummaryCounterTest, shouldRejectRemovingALineThatIsNotCounted)
{
    CSummaryCounter counter;
    counter.Add(MakeItem(Truth::Defect, NG));

    EXPECT_THROW(counter.Remove(MakeItem(Truth::Good, NG)), std::invalid_argument);
    EXPECT_THROW(counter.Remove(MakeItem(Truth::Defect, std::nullopt)), std::invalid_argument);

    counter.Remove(MakeItem(Truth::Defect, NG));
    EXPECT_THROW(counter.Remove(MakeItem(Truth::Defect, NG)), std::invalid_argument);
}
