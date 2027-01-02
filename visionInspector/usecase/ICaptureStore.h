#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>

#include <opencv2/core.hpp>

#include "StorageFailure.h"

struct LocalTime;

/**
 * @brief Keeps captured images as files, in new folders that are named after the time. Several threads may use one object at once.
 */
class ICaptureStore
{
public:
    virtual ~ICaptureStore() = default;

    ICaptureStore(const ICaptureStore&) = delete;
    ICaptureStore& operator=(const ICaptureStore&) = delete;
    ICaptureStore(ICaptureStore&&) = delete;
    ICaptureStore& operator=(ICaptureStore&&) = delete;

    /**
     * @brief Tell how much can be written right now to the disk that the images go to.
     * @return Bytes on the disk of the storage place, or of the nearest folder above it that exists; 0 when that is not known.
     */
    [[nodiscard]] virtual uint64_t GetAvailableBytes() const = 0;

    /**
     * @brief Create the folder for the images of one capture without using one that exists.
     * @param startedAt Time that the capture started, which the folder above the camera is named after.
     * @param sCameraName Name of the camera, which the folder gets as it is.
     * @return Full path `<storage place>/<time>/<camera name>`, with `-2`, `-3` and so on behind a time that is taken, or why it could not be created.
     */
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> CreateFolder(const LocalTime& startedAt, const std::string& sCameraName) = 0;

    /**
     * @brief Create one folder for the sets that several cameras capture together, without using one that exists.
     * @param startedAt Time that the folder is named after.
     * @param cameraNames Names of the cameras, each of which gets a folder of its own in it, named as it is.
     * @return Full path `<storage place>/<time>`, with `-2`, `-3` and so on behind a time that is taken, or why it or the folder of a camera could not be created.
     */
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> CreateSetFolder(const LocalTime& startedAt, std::span<const std::string> cameraNames) = 0;

    /**
     * @brief Save a captured image.
     * @param folder Full path that `CreateFolder` gave, or `<path that CreateSetFolder gave>/<camera name>`.
     * @param sSerialNumber Serial number of the camera.
     * @param number Number of the image in this capture, or of its set in the folder of the sets, from 1.
     * @param image Image of 8 bits with 1 channel or 3 channels in the order blue, green, red.
     * @return Full path `<folder>/<serial number>-<number>.bmp`, or why it could not be saved, in which case no file is left.
     */
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> Save(const std::filesystem::path& folder, const std::string& sSerialNumber, size_t number, const cv::Mat& image) = 0;

protected:
    ICaptureStore() = default;
};
