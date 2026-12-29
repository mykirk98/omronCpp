#pragma once

#include <cstdint>

/**
 * @brief Read how much memory this process uses right now.
 * @return Number of bytes.
 * @throws std::runtime_error The system does not tell.
 */
[[nodiscard]] int64_t GetUsedMemory();
