#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>

#include <opencv2/core.hpp>

#include "CaptureStore.h"
#include "ICaptureStore.h"
#include "LiveCapture.h"
#include "LocalTime.h"
#include "StorageFailure.h"

/**
 * @brief Captured images in files, on a disk that has just enough space for the next one. What the disk of this computer has does not matter.
 */
class CRoomyCaptureStore final : public ICaptureStore
{
public:
    /**
     * @param capturesFolder Full path of the storage place.
     */
    explicit CRoomyCaptureStore(const std::filesystem::path& capturesFolder)
        : m_store{capturesFolder}
    {
    }

    [[nodiscard]] uint64_t GetAvailableBytes() const override
    {
        return CLiveCapture::MINIMUM_FREE_BYTES;
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) override
    {
        return m_store.CreateFolder(startedAt, sCameraName);
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames) override
    {
        return m_store.CreateSetFolder(startedAt, cameraNames);
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) override
    {
        return m_store.Save(folder, sSerialNumber, number, image);
    }

private:
    CCaptureStore m_store;
};
