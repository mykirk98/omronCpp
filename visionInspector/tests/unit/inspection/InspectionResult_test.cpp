#include "InspectionResult.h"

#include <optional>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

static const cv::Size IMAGE_SIZE{700, 500};

static DefectRegion MakeRegion(float left, int iArea)
{
    return DefectRegion{.outline = {{left, 10.0F}, {left + 5.0F, 10.0F}, {left, 20.0F}}, .iArea = iArea};
}

TEST(InspectionResultTest, shouldHaveTheVerdictItWasMadeWith)
{
    EXPECT_EQ(CInspectionResult::Ok(IMAGE_SIZE).GetVerdict(), Verdict::Ok);
    EXPECT_EQ(CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(0.0F, 30)}).GetVerdict(), Verdict::Ng);
    EXPECT_EQ(CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE).GetVerdict(), Verdict::NotJudged);
    EXPECT_EQ(CInspectionResult::Unreadable().GetVerdict(), Verdict::Unreadable);
}

TEST(InspectionResultTest, shouldKeepTheReasonWhenNotJudged)
{
    for (const NotJudgedReason reason : {NotJudgedReason::NoReference, NotJudgedReason::SizeDiffers, NotJudgedReason::PartNotFound})
    {
        EXPECT_EQ(CInspectionResult::NotJudged(reason, IMAGE_SIZE).GetReason(), reason);
    }
}

TEST(InspectionResultTest, shouldHaveNoReasonForOtherVerdicts)
{
    EXPECT_EQ(CInspectionResult::Ok(IMAGE_SIZE).GetReason(), std::nullopt);
    EXPECT_EQ(CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(0.0F, 30)}).GetReason(), std::nullopt);
    EXPECT_EQ(CInspectionResult::Unreadable().GetReason(), std::nullopt);
}

TEST(InspectionResultTest, shouldRejectNgWithoutRegions)
{
    EXPECT_THROW(static_cast<void>(CInspectionResult::Ng(IMAGE_SIZE, {})), std::invalid_argument);
}

TEST(InspectionResultTest, shouldHaveNoRegionsUnlessNg)
{
    EXPECT_TRUE(CInspectionResult::Ok(IMAGE_SIZE).GetRegions().empty());
    EXPECT_TRUE(CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE).GetRegions().empty());
    EXPECT_TRUE(CInspectionResult::Unreadable().GetRegions().empty());
}

TEST(InspectionResultTest, shouldPlaceRegionsFromTheLargest)
{
    const DefectRegion small = MakeRegion(0.0F, 10);
    const DefectRegion large = MakeRegion(100.0F, 300);
    const DefectRegion medium = MakeRegion(200.0F, 20);

    const CInspectionResult result = CInspectionResult::Ng(IMAGE_SIZE, {small, large, medium});

    EXPECT_EQ(result.GetRegions(), (std::vector<DefectRegion>{large, medium, small}));
}

TEST(InspectionResultTest, shouldKnowTheImageSizeUnlessUnreadable)
{
    EXPECT_EQ(CInspectionResult::Ok(IMAGE_SIZE).GetImageSize(), IMAGE_SIZE);
    EXPECT_EQ(CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(0.0F, 30)}).GetImageSize(), IMAGE_SIZE);
    EXPECT_EQ(CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE).GetImageSize(), IMAGE_SIZE);
    EXPECT_EQ(CInspectionResult::Unreadable().GetImageSize(), cv::Size(0, 0));
}

TEST(InspectionResultTest, shouldBeEqualOnlyWithTheSameContent)
{
    const CInspectionResult result = CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(0.0F, 30)});

    EXPECT_EQ(result, CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(0.0F, 30)}));
    EXPECT_NE(result, CInspectionResult::Ng(IMAGE_SIZE, {MakeRegion(1.0F, 30)}));
    EXPECT_NE(result, CInspectionResult::Ok(IMAGE_SIZE));
}
