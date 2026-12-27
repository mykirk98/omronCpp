#include "NameOrder.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

/** @brief Expect every name to come before all names after it, and never the other way round. */
static void ExpectOrder(const std::vector<std::string>& expected)
{
    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_FALSE(names::Less(expected[i], expected[i])) << expected[i] << " before itself";
        for (size_t j = i + 1; j < expected.size(); ++j)
        {
            EXPECT_TRUE(names::Less(expected[i], expected[j])) << expected[i] << " not before " << expected[j];
            EXPECT_FALSE(names::Less(expected[j], expected[i])) << expected[j] << " before " << expected[i];
        }
    }
}

/** @brief Make every text of up to `maximumLength` characters. */
static std::vector<std::string> MakeEveryText(std::string_view characters, size_t maximumLength)
{
    std::vector<std::string> texts{""};
    size_t shorterStart = 0;
    for (size_t length = 1; length <= maximumLength; ++length)
    {
        const size_t shorterEnd = texts.size();
        for (size_t i = shorterStart; i < shorterEnd; ++i)
        {
            for (const char c : characters)
            {
                texts.push_back(texts[i] + c);
            }
        }
        shorterStart = shorterEnd;
    }

    return texts;
}

TEST(NameOrderTest, shouldCompareNumbersBySize)
{
    ExpectOrder({"1.png", "2.png", "10.png", "11.png", "100.png"});
    ExpectOrder({"part2_9.png", "part2_10.png", "part10_1.png"});
}

TEST(NameOrderTest, shouldCompareNumbersOfAnyLength)
{
    // The second and the third are the first two numbers that 64 bits cannot hold.
    ExpectOrder({"9999999999999999999", "18446744073709551616", "18446744073709551617", "99999999999999999999", "100000000000000000000"});
    ExpectOrder({std::string(300, '8') + "1", std::string(300, '8') + "2", "1" + std::string(301, '0')});
}

TEST(NameOrderTest, shouldIgnoreTheCaseOfLetters)
{
    ExpectOrder({"a2.png", "A10.png", "b.png", "C.png", "z2.png", "Z10.png"});
    ExpectOrder({"Part2.png", "part10.PNG", "PART11.png"});
}

TEST(NameOrderTest, shouldPutFewerLeadingZerosFirstWhenTheNumbersAreEqual)
{
    ExpectOrder({"0", "00", "000", "1", "01", "001", "2", "9", "010", "11"});
    // The zeros count before what follows, so the images of two folders do not mix.
    ExpectOrder({"1/a.png", "1/c.png", "01/b.png"});
}

TEST(NameOrderTest, shouldCompareOtherLettersByTheirBytes)
{
    ExpectOrder({"9.png", "z.png", "가.png", "나.png"});
    ExpectOrder({"너트2.png", "너트10.png"});
}

TEST(NameOrderTest, shouldPutTheStartOfANameFirst)
{
    ExpectOrder({"", "a", "a1", "a1b"});
}

TEST(NameOrderTest, shouldOrderNamesThatDifferOnlyInCase)
{
    EXPECT_NE(names::Less("Nut.png", "nut.png"), names::Less("nut.png", "Nut.png"));
}

TEST(NameOrderTest, shouldBeAStrictOrderOfAllNames)
{
    std::vector<std::string> texts = MakeEveryText("01aAb/", 3);
    ASSERT_EQ(texts.size(), 1U + 6U + 36U + 216U);

    std::ranges::stable_sort(texts, names::Less);

    // Every pair agrees with one single line of names, so no three names can run in a circle.
    ExpectOrder(texts);
}
