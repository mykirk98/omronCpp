#include "FolderSelection.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "IImageFolder.h"
#include "ILogger.h"
#include "ImageList.h"
#include "InspectionItem.h"
#include "InspectionSession.h"
#include "Notice.h"
#include "SettingsKeeper.h"

CFolderSelection::CFolderSelection(const IImageFolder& lister, CInspectionSession& datasetSession, CSettingsKeeper& settings, ILogger& logger)
    : m_lister{lister},
      m_datasetSession{datasetSession},
      m_settings{settings},
      m_logger{logger}
{
}

FolderSelectionOutcome CFolderSelection::Run(const std::filesystem::path& folder, std::stop_token stopToken)
{
    if (stopToken.stop_requested())
    {
        return {};
    }

    std::expected<std::vector<InspectionItem>, ListFailure> items = images::MakeDatasetItems(m_lister, folder, stopToken);
    // Asked again instead of looking for `ListFailure::Stopped`, because the stop may have come after the search last asked.
    if (stopToken.stop_requested())
    {
        return {};
    }

    if (!items || items->empty())
    {
        // The notice does not name the folder, so the cause does.
        LogNotice(m_logger, FolderHasNoImages{}, (items ? "no image files in " : "cannot read ") + folder.string());
        return {.imageCount = std::nullopt, .notice = FolderHasNoImages{}};
    }

    const size_t imageCount = items->size();
    m_datasetSession.Replace(std::move(*items));
    m_settings.SetDatasetFolder(folder);
    return {.imageCount = imageCount, .notice = std::nullopt};
}
