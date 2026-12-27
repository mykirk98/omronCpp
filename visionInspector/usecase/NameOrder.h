#pragma once

#include <string_view>

namespace names
{
/**
 * @brief Tell whether a name comes before another one when numbers are compared by size and the case of English letters is ignored.
 * @param left Name or path in UTF-8.
 * @param right Name or path in UTF-8.
 * @return Never true for equal names; two different names always have the same order.
 */
[[nodiscard]] bool Less(std::string_view left, std::string_view right) noexcept;
} // namespace names
