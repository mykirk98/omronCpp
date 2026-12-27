#include "InspectionItem.h"

#include <optional>

#include <gtest/gtest.h>

#include "InspectionResult.h"
#include "SampleItems.h"
#include "SampleResults.h"

TEST(InspectionItemTest, shouldBeMissedWhenADefectIsOk)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, OK)), Mismatch::Missed);
}

TEST(InspectionItemTest, shouldBeMissedWhenADefectCouldNotBeJudged)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, SIZE_DIFFERS)), Mismatch::Missed);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, PART_NOT_FOUND)), Mismatch::Missed);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWithoutAReference)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, NO_REFERENCE)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, NO_REFERENCE)), std::nullopt);
}

TEST(InspectionItemTest, shouldBeAFalseAlarmWhenAGoodPartIsNg)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, NG)), Mismatch::FalseAlarm);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheVerdictIsRight)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, NG)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, OK)), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenAGoodPartIsNotJudged)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, PART_NOT_FOUND)), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheTruthIsUnknown)
{
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, OK)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, NG)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(std::nullopt, PART_NOT_FOUND)), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchBeforeTheInspection)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, std::nullopt)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, std::nullopt)), std::nullopt);
}

TEST(InspectionItemTest, shouldHaveNoMismatchWhenTheImageIsUnreadable)
{
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, UNREADABLE)), std::nullopt);
    EXPECT_EQ(GetMismatch(MakeItem(Truth::Good, UNREADABLE)), std::nullopt);
}

TEST(InspectionItemTest, shouldBeUnreadableOnlyWhenTheInspectionCouldNotReadTheImage)
{
    EXPECT_TRUE(IsUnreadable(MakeItem(Truth::Good, UNREADABLE)));

    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, std::nullopt)));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, OK)));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, NG)));
    EXPECT_FALSE(IsUnreadable(MakeItem(Truth::Good, NO_REFERENCE)));
}
