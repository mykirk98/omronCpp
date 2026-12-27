#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stop_token>

#include "Notice.h"

class CInspectionSession;
class CSettingsKeeper;
class IImageFolder;
class ILogger;

/**
 * @brief What came of selecting a folder. It is empty after a stop.
 */
struct FolderSelectionOutcome
{
    std::optional<size_t> imageCount; ///< Number of images in the new list, or nothing when the old list is kept
    std::optional<Notice> notice;     ///< `FolderHasNoImages` when no image was found
};

/**
 * @brief The selection of the image folder of the dataset mode. The list and the settings change together or not at all.
 */
class CFolderSelection final
{
public:
    /**
     * @param lister Lists the files of the folder; must outlive this object.
     * @param datasetSession List of the dataset mode; must outlive this object.
     * @param settings Keeps the selected folder for the next start; must outlive this object.
     * @param logger Gets one line for each folder without images, and one when folders below could not be read; must outlive this object.
     */
    CFolderSelection(const IImageFolder& lister, CInspectionSession& datasetSession, CSettingsKeeper& settings, ILogger& logger);

    /**
     * @brief Replace the list with the images of a folder, unless it has none.
     * @param folder Full path of the folder.
     * @param stopToken Checked until the list is replaced; a stop leaves everything as it was.
     * @return Number of images, a notice when there are none, or neither after a stop.
     */
    [[nodiscard]] FolderSelectionOutcome Run(const std::filesystem::path& folder, std::stop_token stopToken);

private:
    const IImageFolder& m_lister;
    CInspectionSession& m_datasetSession;
    CSettingsKeeper& m_settings;
    ILogger& m_logger;
};
