#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "ICaptureStore.h"
#include "LocalTime.h"
#include "StorageFailure.h"

/**
 * @brief Folders and files that exist only as paths below `/captures`. Everything works at first, and the disk never gets full by itself.
 */
class CFakeCaptureStore final : public ICaptureStore
{
public:
    /**
     * @param calls List that gets a line such as `Save /captures/2026-12-27_13-03-26/nut/A1-3.bmp` or `CreateSetFolder 2026-12-27_13-03-26 nut, bolt` for every call; read it only while nobody calls a fake that shares it.
     */
    explicit CFakeCaptureStore(std::vector<std::string>& calls)
        : m_calls{calls}
    {
    }

    /**
     * @brief Set how much can be written to the disk from now on.
     * @param availableBytes Bytes that the code under test is told, whatever it saves.
     */
    void SetAvailableBytes(uint64_t availableBytes)
    {
        const std::scoped_lock lock{m_mutex};
        m_availableBytes = availableBytes;
    }

    /**
     * @brief Set whether creating a folder, for one capture or for sets, works from now on.
     * @param result Nothing when it works, or why it does not.
     */
    void SetCreateFolderResult(std::expected<void, StorageFailure> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_createFolderResult = std::move(result);
    }

    /**
     * @brief Set whether saving an image works from now on.
     * @param result Nothing when it works, or why it does not.
     */
    void SetSaveResult(std::expected<void, StorageFailure> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_saveResult = std::move(result);
    }

    /**
     * @brief Run code in the middle of every save, such as code that looks at the image, throws or calls `SetSaveResult` for this save.
     * @param onSave Gets the image, which the store does not keep, on the thread that saves; set it while nothing is being saved.
     */
    void SetOnSave(std::function<void(const cv::Mat& image)> onSave)
    {
        m_onSave = std::move(onSave);
    }

    [[nodiscard]] uint64_t GetAvailableBytes() const override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.emplace_back("GetAvailableBytes");
        return m_availableBytes;
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) override
    {
        const std::scoped_lock lock{m_mutex};
        return CreateTimeFolder("CreateFolder", startedAt, sCameraName).transform([&sCameraName](const std::filesystem::path& timeFolder) { return timeFolder / sCameraName; });
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames) override
    {
        std::string sNames;
        for (const std::string& sCameraName : cameraNames)
        {
            sNames += (sNames.empty() ? "" : ", ") + sCameraName;
        }

        const std::scoped_lock lock{m_mutex};
        return CreateTimeFolder("CreateSetFolder", startedAt, sNames);
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) override
    {
        const std::filesystem::path file = folder / std::format("{}-{}.bmp", sSerialNumber, number);
        {
            const std::scoped_lock lock{m_mutex};
            m_calls.push_back(std::format("Save {}", file.string()));
        }

        // Without the lock, because this code may change what the save answers.
        if (m_onSave)
        {
            m_onSave(image);
        }

        const std::scoped_lock lock{m_mutex};
        return m_saveResult.transform([&file] { return file; });
    }

private:
    /** @brief Note a call and give it a folder that no other call got, or the failure that the test set; the caller holds the lock. */
    std::expected<std::filesystem::path, StorageFailure> CreateTimeFolder(std::string_view sFunction, const LocalTime& startedAt, const std::string& sCameraNames)
    {
        const std::string sTime = std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", startedAt.iYear, startedAt.iMonth, startedAt.iDay, startedAt.iHour, startedAt.iMinute, startedAt.iSecond);
        m_calls.push_back(std::format("{} {} {}", sFunction, sTime, sCameraNames));
        if (!m_createFolderResult)
        {
            return std::unexpected{m_createFolderResult.error()};
        }

        const size_t folderCount = ++m_folderCounts[sTime];
        return std::filesystem::path{"/captures"} / (folderCount == 1 ? sTime : std::format("{}-{}", sTime, folderCount));
    }

    std::vector<std::string>& m_calls;
    mutable std::mutex m_mutex;
    uint64_t m_availableBytes = std::numeric_limits<uint64_t>::max();
    std::expected<void, StorageFailure> m_createFolderResult;
    std::expected<void, StorageFailure> m_saveResult;
    std::map<std::string, size_t> m_folderCounts; ///< How many folders each time already has
    std::function<void(const cv::Mat& image)> m_onSave;
};
