#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <vector>

#include <opencv2/core.hpp>

#include "IImageFolder.h"
#include "IImageReader.h"

/**
 * @brief The image files on the disk. A file that lacks its end counts as unreadable, but damage before the end is noticed only in a PNG file.
 */
class CImageFiles final : public IImageReader, public IImageFolder
{
public:
    /** @brief Read an image turned as its file tells and without its transparency, which leaves black behind in some TIFF files. */
    [[nodiscard]] std::optional<cv::Mat> Read(const std::filesystem::path& file) const override;

    /** @brief Leave out links to folders, which could lead back up, and folders below that cannot be read. */
    [[nodiscard]] std::expected<std::vector<std::filesystem::path>, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const override;
};
