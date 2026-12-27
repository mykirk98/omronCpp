#include "InspectionItem.h"

#include <optional>
#include <utility>

#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "InspectionResult.h"

static const cv::Size IMAGE_SIZE{700, 700};

static InspectionItem MakeItem(std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    return InspectionItem{.file = "/images/001.png", .sName = "001.png", .truth = truth, .capturedAt = std::nullopt, .result = std::move(result)};
}

static CInspectionResult MakeNg()
{
    return CInspectionResult::Ng(IMAGE_SIZE, {DefectRegion{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12}});
}

TEST(InspectionItemTest, shouldBeMissedWhenADefectIsOk)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, CInspectionResult::Ok(IMAGE_SIZE))), Mismatch::Missed);
}

TEST(InspectionItemTest, shouldBeMissedWhenADefectIsNotJudged)
{
    for (const NotJudgedReason reason : {NotJudgedReason::NoReference, NotJudgedReason::SizeDiffers, NotJudgedReason::PartNotFound})
    {
        EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, CInspectionResult::NotJudged(reason, IMAGE_SIZE))), Mismatch::Missed);
    }
}

TEST(InspectionItemTest, shouldBeAFalseAlarmWhenAGoodPartIsNg)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, MakeNg())), Mismatch::FalseAlarm);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheVerdictIsRight)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, MakeNg())), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, CInspectionResult::Ok(IMAGE_SIZE))), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenAGoodPartIsNotJudged)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE))), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheTruthIsUnknown)
{
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, CInspectionResult::Ok(IMAGE_SIZE))), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, MakeNg())), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE))), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchBeforeTheInspection)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, std::nullopt)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, std::nullopt)), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheImageIsUnreadable)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, CInspectionResult::Unreadable())), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, CInspectionResult::Unreadable())), std::nullopt);
}

TEST(InspectionItemTest, shouldBeUnreadableOnlyWhenTheInspectionCouldNotReadTheImage)
{
    EXPECT_TRUE(IsUnreadable(MakeItem(Truth::Good, CInspectionResult::Unreadable())));

    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, std::nullopt)));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, CInspectionResult::Ok(IMAGE_SIZE))));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, MakeNg())));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE))));
}
