#pragma once

#include <chrono>
#include <functional>

/**
 * @brief Wait until something is true, or tell that it did not get true in time.
 * @param isTrue Tells whether it is true now; it is called again and again.
 * @param limit Longest time to wait, shorter than the time limit of ctest, so that a test which fails can still end what it started.
 */
[[nodiscard]] bool WaitUntil(const std::function<bool()>& isTrue, std::chrono::seconds limit = std::chrono::seconds{60});
