#pragma once

/**
 * @brief One function for each type of a `std::variant`, to pass to `std::visit`. A type without its function does not compile.
 */
template <typename... Functions>
struct Overloaded : Functions...
{
    using Functions::operator()...;
};
