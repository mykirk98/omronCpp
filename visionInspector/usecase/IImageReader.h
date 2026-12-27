#pragma once

#include <filesystem>
#include <optional>

#include <opencv2/core.hpp>

/**
 * @brief Reads image files. Several threads may use one object at once.
 */
class IImageReader
{
public:
    virtual ~IImageReader() = default;

    IImageReader(const IImageReader&) = delete;
    IImageReader& operator=(const IImageReader&) = delete;
    IImageReader(IImageReader&&) = delete;
    IImageReader& operator=(IImageReader&&) = delete;

    /**
     * @brief Read an image file.
     * @param file Full path of the file.
     * @return Image of 8 bits with 1 channel or 3 channels in the order blue, green, red; nothing when the file cannot be read as an image.
     */
    [[nodiscard]] virtual std::optional<cv::Mat> Read(const std::filesystem::path& file) const = 0;

protected:
    IImageReader() = default;
};
