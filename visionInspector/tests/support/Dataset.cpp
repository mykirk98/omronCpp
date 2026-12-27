#include "Dataset.h"

#include <cstdlib>

#include <gtest/gtest.h>

std::optional<std::filesystem::path> FindDataset()
{
    const char* const pszFolder = std::getenv("MVTEC_AD_DIR");
    return pszFolder != nullptr && *pszFolder != '\0' ? std::optional<std::filesystem::path>{pszFolder} : std::nullopt;
}

void SkipWithoutDataset()
{
    if (!FindDataset().has_value())
    {
        GTEST_SKIP() << "MVTEC_AD_DIR does not name the folder of the MVTec AD dataset.";
    }
}
