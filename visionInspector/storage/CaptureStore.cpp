#include "CaptureStore.h"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <string>
#include <system_error>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "AtomicWrite.h"
#include "FileNames.h"
#include "ICaptureStore.h"
#include "StorageFailure.h"

/** @brief Create a folder and those above it, or tell the cause for the log; one that exists is fine. */
static std::expected<void, std::string> CreateFolders(const std::filesystem::path& folder)
{
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error)
    {
        return std::unexpected{"cannot create " + folder.string() + ": " + error.message()};
    }

    return {};
}

/** @brief Create a folder that did not exist, with a number behind its name when the name is taken, or tell the cause for the log. */
static std::expected<std::filesystem::path, std::string> CreateNewFolder(const std::filesystem::path& parent, const std::string& sName)
{
    const std::filesystem::path folder = files::FindFreePath(parent, sName, "");
    std::error_code error;
    // No error means that the folder has come into being since its name was free, and then it belongs to another capture.
    if (!std::filesystem::create_directory(folder, error))
    {
        return std::unexpected{"cannot create " + folder.string() + ": " + (error ? error.message() : "it exists by now")};
    }

    return folder;
}

/** @brief Create a folder for every camera in the folder of a time, which it gives back, or tell the cause for the log. */
static std::expected<std::filesystem::path, std::string> CreateCameraFolders(const std::filesystem::path& timeFolder, std::span<const std::string> cameraNames)
{
    for (const std::string& sCameraName : cameraNames)
    {
        if (const std::expected<void, std::string> created = CreateFolders(timeFolder / sCameraName); !created)
        {
            return std::unexpected{created.error()};
        }
    }

    return timeFolder;
}

/** @brief Tell how many bytes OpenCV writes to the BMP file of an image. */
static size_t GetFileSize(const cv::Mat& image)
{
    static constexpr size_t HEADER_SIZE = 54;
    static constexpr size_t GRAY_TABLE_SIZE = 1024;
    // The file fills every row up to a multiple of 4 bytes.
    const size_t rowSize = (image.cols * image.elemSize() + 3) / 4 * 4;
    return HEADER_SIZE + (image.channels() == 1 ? GRAY_TABLE_SIZE : 0) + rowSize * image.rows;
}

static std::expected<void, std::string> WriteImage(const std::filesystem::path& file, const cv::Mat& image)
{
    // OpenCV would not tell why it cannot open a file.
    if (const std::ofstream stream{file}; !stream.is_open())
    {
        return std::unexpected{"cannot open the temporary file: " + std::generic_category().message(errno)};
    }

    const bool bWritten = cv::imwrite(file.string(), image);
    // OpenCV does not tell why it failed either, but the system call below it does.
    const int iCause = errno;
    std::error_code error;
    // OpenCV overlooks that the last part of a file did not fit on the disk, but then the file is too short.
    if (!bWritten || std::filesystem::file_size(file, error) != GetFileSize(image))
    {
        return std::unexpected{"not everything was written: " + std::generic_category().message(iCause)};
    }

    return {};
}

CCaptureStore::CCaptureStore(const std::filesystem::path& capturesFolder)
    : m_capturesFolder{capturesFolder}
{
}

uint64_t CCaptureStore::GetAvailableBytes() const
{
    std::filesystem::path folder = m_capturesFolder;
    std::error_code error;
    // Going up is right only for a folder that is known to be missing, not for one that cannot be looked at.
    while (!std::filesystem::exists(folder, error) && !error)
    {
        folder = folder.parent_path();
    }

    const std::filesystem::space_info space = std::filesystem::space(folder, error);
    return error ? 0 : space.available;
}

std::expected<std::filesystem::path, StorageFailure> CCaptureStore::CreateFolder(const LocalTime& startedAt, const std::string& sCameraName)
{
    return CreateSetFolder(startedAt, std::span{&sCameraName, 1})
        .transform([&sCameraName](const std::filesystem::path& timeFolder) { return timeFolder / sCameraName; });
}

std::expected<std::filesystem::path, StorageFailure> CCaptureStore::CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames)
{
    return CreateFolders(m_capturesFolder)
        .and_then([&] { return CreateNewFolder(m_capturesFolder, files::FormatTimeName(startedAt)); })
        .and_then([cameraNames](const std::filesystem::path& timeFolder) { return CreateCameraFolders(timeFolder, cameraNames); })
        .transform_error([this](const std::string& sCause) { return StorageFailure{.folder = m_capturesFolder, .sCause = sCause}; });
}

std::expected<std::filesystem::path, StorageFailure> CCaptureStore::Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image)
{
    const std::filesystem::path file = folder / std::format("{}-{}.bmp", sSerialNumber, number);
    return files::WriteAtomically(file, [&image](const std::filesystem::path& temporary) { return WriteImage(temporary, image); })
        .transform([&file] { return file; })
        .transform_error([&folder](const std::string& sCause) { return StorageFailure{.folder = folder, .sCause = sCause}; });
}
