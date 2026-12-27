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

TEST(InspectionItemTest, shouldBeMissedWhenADefectIsNotJudged)
{
    for (const CInspectionResult& result : {NO_REFERENCE, SIZE_DIFFERS, PART_NOT_FOUND})
    {
        EXPECT_EQ(GetMismatch(MakeItem(Truth::Defect, result)), Mismatch::Missed);
    }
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
