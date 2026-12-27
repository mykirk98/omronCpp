#pragma once

#include <filesystem>
#include <optional>

/**
 * @brief Find the folder of the MVTec AD dataset, which the repository may not contain.
 * @return Full path of the folder, or nothing when the environment variable `MVTEC_AD_DIR` does not name one.
 */
[[nodiscard]] std::optional<std::filesystem::path> FindDataset();

/**
 * @brief Skip the test that is about to run when there is no dataset; only `SetUp` can call this.
 */
void SkipWithoutDataset();
