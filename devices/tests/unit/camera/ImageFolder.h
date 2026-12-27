#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "FakeCamera.h"

/**
 * @brief Temporary folder for the images that the code under test saves from one camera. It is deleted together with this object.
 */
class CImageFolder final
{
public:
    /**
     * @param camera Camera that the images come from
     */
    explicit CImageFolder(const KnownCamera& camera);
    ~CImageFolder();

    CImageFolder(const CImageFolder&) = delete;
    CImageFolder& operator=(const CImageFolder&) = delete;
    CImageFolder(CImageFolder&&) = delete;
    CImageFolder& operator=(CImageFolder&&) = delete;

    /**
     * @brief Get the folder to hand to the code under test.
     * @return Base folder, which does not exist until something is saved
     */
    const std::filesystem::path& GetPath() const noexcept;

    /**
     * @brief Get the file that belongs to a frame.
     * @param frameID Number of the frame
     * @return Path of the file, which exists once the frame is saved
     */
    std::filesystem::path GetFile(uint64_t frameID) const;

    /**
     * @brief Read the image that was saved for a frame.
     * @param frameID Number of the frame
     * @return All bytes of the image
     */
    std::vector<uint8_t> LoadPixels(uint64_t frameID) const;

private:
    const KnownCamera m_camera;
    const std::filesystem::path m_path;
};
