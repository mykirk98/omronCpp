#include "Startup.h"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <utility>
#include <vector>

#include "IImageFolder.h"
#include "ILogger.h"
#include "ImageList.h"
#include "InspectionItem.h"
#include "InspectionSession.h"
#include "Mode.h"
#include "Notice.h"
#include "ReferenceShelf.h"
#include "Settings.h"
#include "SettingsKeeper.h"

/** @brief List the images of the selected folder, which are none when no folder is selected. */
static std::expected<std::vector<InspectionItem>, ListFailure> ListImages(const IImageFolder& lister, const std::optional<std::filesystem::path>& folder, const std::stop_token& stopToken)
{
    if (!folder)
    {
        return std::vector<InspectionItem>{};
    }

    return images::MakeDatasetItems(lister, *folder, stopToken);
}

CStartup::CStartup(CSettingsKeeper& settings, CReferenceShelf& references, CInspectionSession& datasetSession, const StartupPorts& ports, bool bCameraSdk)
    : m_settings{settings},
      m_references{references},
      m_datasetSession{datasetSession},
      m_ports{ports},
      m_bCameraSdk{bCameraSdk}
{
}

std::optional<StartupOutcome> CStartup::Run(std::stop_token stopToken)
{
    if (stopToken.stop_requested())
    {
        return std::nullopt;
    }

    std::vector<Notice> notices;
    if (!m_settings.Load())
    {
        notices.emplace_back(SettingsUnreadable{});
    }

    const std::optional<std::filesystem::path> folder = m_settings.Get().datasetFolder;
    std::expected<std::vector<InspectionItem>, ListFailure> items = ListImages(m_ports.lister, folder, stopToken);

    // The changes begin here. No stop is looked at after this, so that it never leaves only some of them,
    // and a search that was stopped is not taken for a missing folder.
    if (stopToken.stop_requested())
    {
        return std::nullopt;
    }

    if (!m_bCameraSdk)
    {
        m_settings.SetMode(Mode::Dataset);
    }

    if (!items)
    {
        notices.emplace_back(ForgetFolder(*folder));
    }

    m_datasetSession.Replace(std::move(items).value_or(std::vector<InspectionItem>{}));
    LoadReferences(notices);
    return StartupOutcome{.settings = m_settings.Get(), .datasetReference = m_references.GetInfo(Mode::Dataset), .liveReference = m_references.GetInfo(Mode::Live), .notices = std::move(notices)};
}

LastFolderMissing CStartup::ForgetFolder(const std::filesystem::path& folder)
{
    LastFolderMissing notice{.folder = folder};
    LogNotice(m_ports.logger, notice, "the folder does not exist or cannot be read");
    m_settings.SetDatasetFolder(std::nullopt);
    return notice;
}

void CStartup::LoadReferences(std::vector<Notice>& notices)
{
    const Mode currentMode = m_settings.Get().mode;
    const Mode otherMode = currentMode == Mode::Dataset ? Mode::Live : Mode::Dataset;
    for (const Mode mode : {otherMode, currentMode})
    {
        if (!m_references.Load(mode))
        {
            notices.emplace_back(ReferenceUnreadable{.mode = mode});
        }
    }
}
