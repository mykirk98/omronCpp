#include "CsvText.h"

#include <gtest/gtest.h>

TEST(FormatCell, shouldLeaveATextAsItIsWhenNothingInItEndsACell)
{
    EXPECT_EQ(csv::FormatCell("금속 너트; a'b\\c\td"), "금속 너트; a'b\\c\td");
    EXPECT_EQ(csv::FormatCell(""), "");
}

TEST(FormatCell, shouldKeepATextWithACommaInOneCell)
{
    EXPECT_EQ(csv::FormatCell("너트, 금속"), R"("너트, 금속")");
}

TEST(FormatCell, shouldKeepATextWithQuotesInOneCell)
{
    EXPECT_EQ(csv::FormatCell(R"(a "good" nut)"), R"("a ""good"" nut")");
}

TEST(FormatCell, shouldKeepATextWithALineBreakInOneCell)
{
    EXPECT_EQ(csv::FormatCell("a\nb"), "\"a\nb\"");
    EXPECT_EQ(csv::FormatCell("a\rb"), "\"a\rb\"");
    EXPECT_EQ(csv::FormatCell("a\r\nb"), "\"a\r\nb\"");
}

TEST(FormatCell, shouldKeepATextWithAllOfThemInOneCell)
{
    EXPECT_EQ(csv::FormatCell("\",\r\n\""), "\"\"\",\r\n\"\"\"");
}
