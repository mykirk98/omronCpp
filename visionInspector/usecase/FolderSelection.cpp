#include "FolderSelection.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>

#include "IImageFolder.h"
#include "ILogger.h"
#include "ImageList.h"
#include "InspectionSession.h"
#include "Notice.h"
#include "SettingsKeeper.h"

/** @brief Log why the old list is kept, naming the folder in the cause because the notice does not. */
static FolderSelectionOutcome ReportNoImages(ILogger& logger, const std::string& sCause)
{
    LogNotice(logger, FolderHasNoImages{}, sCause);
    return {.imageCount = std::nullopt, .notice = FolderHasNoImages{}};
}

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

    std::expected<images::DatasetItems, ListFailure> found = images::MakeDatasetItems(m_lister, folder, stopToken);
    // Asked again instead of looking for `ListStopped`, because the stop may have come after the search last asked.
    if (stopToken.stop_requested())
    {
        return {};
    }

    if (!found)
    {
        return ReportNoImages(m_logger, "cannot read " + folder.string() + ": " + std::get<FolderUnreadable>(found.error()).sCause);
    }

    images::LogSkippedFolders(m_logger, found->skippedFolders);
    if (found->items.empty())
    {
        return ReportNoImages(m_logger, "no image files in " + folder.string());
    }

    const size_t imageCount = found->items.size();
    m_datasetSession.Replace(std::move(found->items));
    m_settings.SetDatasetFolder(folder);
    return {.imageCount = imageCount, .notice = std::nullopt};
}
