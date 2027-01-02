#include "SetText.h"

#include <cstddef>
#include <string>

#include <gtest/gtest.h>

/** @brief Write the number of a set the way the screen shows it. */
static std::string GetText(size_t number)
{
    return GetSetNumberText(number).toStdString();
}

TEST(SetTextTest, shouldWriteTheNumberOfASetInThreeDigits)
{
    EXPECT_EQ(GetText(1), "001");
    EXPECT_EQ(GetText(3), "003");
    EXPECT_EQ(GetText(12), "012");
    EXPECT_EQ(GetText(999), "999");
}

TEST(SetTextTest, shouldWriteEveryDigitOfALongerNumber)
{
    EXPECT_EQ(GetText(1000), "1000");
    EXPECT_EQ(GetText(12345), "12345");
}
