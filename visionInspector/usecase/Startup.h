#pragma once

#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "Notice.h"
#include "ReferenceInfo.h"
#include "Settings.h"
#include "Workspace.h"

class CInspectionSession;
class CReferenceShelf;
class CSettingsKeeper;
class IImageFolder;
class ILogger;

/**
 * @brief What the program starts with.
 */
struct StartupOutcome
{
    Settings settings;                             ///< Settings from now on, without a missing folder and without a mode that needs a missing camera SDK
    std::optional<ReferenceInfo> datasetReference; ///< Reference of the dataset mode, or nothing when it has none
    std::optional<ReferenceInfo> liveReference;    ///< Reference of the live mode, or nothing when it has none
    std::vector<Notice> notices;                   ///< Problems in the order in which they were found, so the last one is the one to show
    bool bOtherReferenceUnreadable = false;        ///< The reference of the mode that is not in use could not be read, which no notice tells yet
    Workspace workspace = Workspace::Inspect;      ///< Workspace to show, which is not the one in the settings when that one needs a missing camera SDK
};

/**
 * @brief What `CStartup` uses outside the program.
 */
struct StartupPorts
{
    const IImageFolder& lister; ///< Lists the files of the image folder
    ILogger& logger;            ///< Gets a line when the image folder is missing or folders below it could not be read
};

/**
 * @brief The return to where a person left the program the last time. It inspects nothing.
 */
class CStartup final
{
public:
    /**
     * @param settings Settings to load; must outlive this object.
     * @param references References to load; must outlive this object.
     * @param datasetSession List that gets the images of the saved folder; must outlive this object.
     * @param ports What the start uses outside the program; what it refers to must outlive this object.
     * @param bCameraSdk Whether the program was built with the camera SDK, which the live mode and the camera workspace need.
     */
    CStartup(CSettingsKeeper& settings, CReferenceShelf& references, CInspectionSession& datasetSession, const StartupPorts& ports, bool bCameraSdk);

    /**
     * @brief Load what was saved, and go on without the parts that are missing or cannot be read.
     * @param stopToken Stops the start before it changes the saved settings or the list, but not after that.
     * @return What the program starts with, or nothing when a stop came first and nothing was changed.
     */
    [[nodiscard]] std::optional<StartupOutcome> Run(std::stop_token stopToken);

private:
    /** @brief Select no folder in place of a missing one, and log that it is missing. */
    LastFolderMissing ForgetFolder(const std::filesystem::path& folder, const std::string& sCause);

    /** @brief Load the reference of each mode, and note which one cannot be read. */
    void LoadReferences(StartupOutcome& outcome);

    CSettingsKeeper& m_settings;
    CReferenceShelf& m_references;
    CInspectionSession& m_datasetSession;
    const StartupPorts m_ports;
    const bool m_bCameraSdk;
};
