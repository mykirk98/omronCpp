#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "FakeCamera.h"

/**
 * @brief Temporary folder for the images that the code under test saves. It is deleted together with this object.
 */
class CImageFolder final
{
public:
    CImageFolder();
    ~CImageFolder();

    CImageFolder(const CImageFolder&) = delete;
    CImageFolder& operator=(const CImageFolder&) = delete;
    CImageFolder(CImageFolder&&) = delete;
    CImageFolder& operator=(CImageFolder&&) = delete;

    /**
     * @brief Get the folder to hand to the code under test.
     * @return Base folder, which does not exist until the code under test creates it
     */
    const std::filesystem::path& GetPath() const noexcept;

    /**
     * @brief Get the folders that the code under test created in the base folder, one for each capture.
     * @return Paths in the order of their names, so the capture that started first comes first
     */
    std::vector<std::filesystem::path> GetCaptures() const;

private:
    const std::filesystem::path m_path;
};

/**
 * @brief Get the file that belongs to a frame.
 * @param folder Folder that the images of all cameras are saved in
 * @param camera Camera that the frame comes from
 * @param frameID Number of the frame
 * @return Path of the file, which exists once the frame is saved
 */
std::filesystem::path GetImageFile(const std::filesystem::path& folder, const KnownCamera& camera, uint64_t frameID);

/**
 * @brief Read a saved image.
 * @param file Path of the image
 * @return All bytes of the image
 */
std::vector<uint8_t> LoadPixels(const std::filesystem::path& file);
