#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "IImageReader.h"

/**
 * @brief Image files in memory. A file without an image cannot be read, as if it were broken or deleted.
 */
class CFakeImageReader final : public IImageReader
{
public:
    /**
     * @brief Give a file an image, which many files may share.
     * @param file Full path of the file.
     * @param image Image that the code under test gets a copy of, in a format that `IImageReader` allows.
     */
    void SetImage(const std::filesystem::path& file, const cv::Mat& image)
    {
        const std::scoped_lock lock{m_mutex};
        m_images.insert_or_assign(file, image);
    }

    /**
     * @brief Make a file unreadable from now on, even in the middle of its read.
     * @param file Full path of the file.
     */
    void RemoveImage(const std::filesystem::path& file)
    {
        const std::scoped_lock lock{m_mutex};
        m_images.erase(file);
    }

    /**
     * @brief Run code in the middle of every read, such as code that requests a stop, waits or throws.
     * @param onRead Gets the file, which `GetReadFiles` already holds, on the thread that reads; set it while nothing is being read.
     */
    void SetOnRead(std::function<void(const std::filesystem::path& file)> onRead)
    {
        m_onRead = std::move(onRead);
    }

    /**
     * @brief Tell which files the code under test tried to read.
     * @return Files in the order of the reads, with those that could not be read.
     */
    [[nodiscard]] std::vector<std::filesystem::path> GetReadFiles() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_readFiles;
    }

    [[nodiscard]] std::optional<cv::Mat> Read(const std::filesystem::path& file) const override
    {
        RecordRead(file);
        if (m_onRead)
        {
            m_onRead(file);
        }

        const std::optional<cv::Mat> image = FindImage(file);
        return image ? std::optional{image->clone()} : std::nullopt;
    }

private:
    void RecordRead(const std::filesystem::path& file) const
    {
        const std::scoped_lock lock{m_mutex};
        m_readFiles.push_back(file);
    }

    [[nodiscard]] std::optional<cv::Mat> FindImage(const std::filesystem::path& file) const
    {
        const std::scoped_lock lock{m_mutex};
        const auto found = m_images.find(file);
        return found == m_images.end() ? std::nullopt : std::optional{found->second};
    }

    mutable std::mutex m_mutex;
    std::map<std::filesystem::path, cv::Mat> m_images;
    std::function<void(const std::filesystem::path& file)> m_onRead;
    mutable std::vector<std::filesystem::path> m_readFiles;
};
