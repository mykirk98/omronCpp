#pragma once

#include <cstddef>
#include <functional>

/**
 * @brief Receives how many of all images were handled, on the thread that does the work.
 */
using ProgressCallback = std::function<void(size_t done, size_t total)>;
