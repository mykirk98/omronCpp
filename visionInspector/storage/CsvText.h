#pragma once

#include <string>
#include <string_view>

namespace csv
{
/** @brief Start of every CSV file, without which Excel does not show Korean text correctly. */
inline constexpr std::string_view BYTE_ORDER_MARK{"\xEF\xBB\xBF"};

/**
 * @brief Write a value so that all of it stays in one cell.
 * @param value Text as it is, which may hold commas, quotes and line breaks.
 * @return Text to put between two commas of a line, in quotes only when the value needs them.
 */
[[nodiscard]] std::string FormatCell(std::string_view value);
} // namespace csv
