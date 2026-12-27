#pragma once

#include <filesystem>
#include <string>
#include <vector>

/**
 * @brief An empty folder that no other test uses. It is removed with everything in it at the end of this object.
 */
class CTempFolder final
{
public:
    /**
     * @throws std::system_error The folder cannot be created.
     */
    CTempFolder();

    ~CTempFolder();

    CTempFolder(const CTempFolder&) = delete;
    CTempFolder& operator=(const CTempFolder&) = delete;
    CTempFolder(CTempFolder&&) = delete;
    CTempFolder& operator=(CTempFolder&&) = delete;

    /**
     * @brief Tell where the folder is.
     * @return Full path of the folder.
     */
    [[nodiscard]] const std::filesystem::path& GetPath() const noexcept;

private:
    const std::filesystem::path m_path;
};

/**
 * @brief Read everything that is in a file.
 * @param file Path of the file.
 * @return Bytes of the file as they are; none when it cannot be read.
 */
[[nodiscard]] std::string ReadText(const std::filesystem::path& file);

/**
 * @brief List what is directly in a folder, hidden files and folders included.
 * @param folder Path of the folder.
 * @return Names in no particular order.
 * @throws std::filesystem::filesystem_error The folder cannot be read.
 */
[[nodiscard]] std::vector<std::string> ListNames(const std::filesystem::path& folder);
