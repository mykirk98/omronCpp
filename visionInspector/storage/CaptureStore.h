#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>

#include <opencv2/core.hpp>

#include "ICaptureStore.h"
#include "StorageFailure.h"

struct LocalTime;

/**
 * @brief Captured images in BMP files, in a new folder for every capture.
 */
class CCaptureStore final : public ICaptureStore
{
public:
    /**
     * @param capturesFolder Full path of the storage place, created together with the folder of the first capture.
     */
    explicit CCaptureStore(const std::filesystem::path& capturesFolder);

    [[nodiscard]] uint64_t GetAvailableBytes() const override;

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) override;

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) override;

private:
    std::filesystem::path m_capturesFolder;
};
