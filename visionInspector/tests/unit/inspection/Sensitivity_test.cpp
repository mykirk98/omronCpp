#include "Sensitivity.h"

#include <optional>

#include <gtest/gtest.h>

TEST(SensitivityTest, shouldStartAtFive)
{
    const CSensitivity sensitivity;

    EXPECT_EQ(sensitivity.GetLevel(), 5);
}

TEST(SensitivityTest, shouldAcceptEveryLevelFromOneToTen)
{
    for (int iLevel = 1; iLevel <= 10; ++iLevel)
    {
        const std::optional<CSensitivity> sensitivity = CSensitivity::FromLevel(iLevel);

        ASSERT_TRUE(sensitivity.has_value()) << "level " << iLevel;
        EXPECT_EQ(sensitivity->GetLevel(), iLevel);
    }
}

TEST(SensitivityTest, shouldRejectLevelBelowOne)
{
    EXPECT_FALSE(CSensitivity::FromLevel(0).has_value());
}

TEST(SensitivityTest, shouldRejectLevelAboveTen)
{
    EXPECT_FALSE(CSensitivity::FromLevel(11).has_value());
}

TEST(SensitivityTest, shouldBeEqualOnlyAtTheSameLevel)
{
    EXPECT_EQ(CSensitivity::FromLevel(5), CSensitivity{});
    EXPECT_NE(CSensitivity::FromLevel(6), CSensitivity{});
}
