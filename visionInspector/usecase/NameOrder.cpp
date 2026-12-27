#include "NameOrder.h"

#include <algorithm>
#include <compare>
#include <string_view>

static bool IsDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}

/** @brief Get the byte that decides the place of a character, the same for both cases of an English letter. */
static unsigned char GetRank(char c) noexcept
{
    // `std::tolower` follows the language of the computer, which may change bytes of other letters.
    return static_cast<unsigned char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

/** @brief Cut the number off the front of a text that starts with one. */
static std::string_view TakeNumber(std::string_view& text) noexcept
{
    const std::string_view number{text.begin(), std::ranges::find_if_not(text, IsDigit)};
    text.remove_prefix(number.size());
    return number;
}

static std::string_view SkipZeros(std::string_view number) noexcept
{
    return {std::ranges::find_if(number, [](char c) { return c != '0'; }), number.end()};
}

static std::strong_ordering CompareNumbers(std::string_view left, std::string_view right) noexcept
{
    // Digits are compared as text, because a number in a name can be too long for any integer.
    const std::string_view leftDigits = SkipZeros(left);
    const std::string_view rightDigits = SkipZeros(right);
    if (leftDigits.size() != rightDigits.size())
    {
        return leftDigits.size() <=> rightDigits.size();
    }

    if (leftDigits != rightDigits)
    {
        return leftDigits <=> rightDigits;
    }

    return left.size() <=> right.size();
}

/** @brief Cut a number off both texts, or else one character, and compare the two. */
static std::strong_ordering CompareFronts(std::string_view& left, std::string_view& right) noexcept
{
    if (IsDigit(left.front()) && IsDigit(right.front()))
    {
        const std::string_view leftNumber = TakeNumber(left);
        const std::string_view rightNumber = TakeNumber(right);
        return CompareNumbers(leftNumber, rightNumber);
    }

    const std::strong_ordering order = GetRank(left.front()) <=> GetRank(right.front());
    left.remove_prefix(1);
    right.remove_prefix(1);
    return order;
}

bool names::Less(std::string_view left, std::string_view right) noexcept
{
    std::string_view leftRest = left;
    std::string_view rightRest = right;
    while (!leftRest.empty() && !rightRest.empty())
    {
        const std::strong_ordering order = CompareFronts(leftRest, rightRest);
        if (order != std::strong_ordering::equal)
        {
            return order == std::strong_ordering::less;
        }
    }

    if (leftRest.empty() != rightRest.empty())
    {
        return leftRest.empty();
    }

    // Names that differ only in case need an order too, or sorting could swap them from time to time.
    return left < right;
}
