#include <algorithm>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QList>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QQmlError>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "AppFolders.h"
#include "CameraDeskViewModel.h"
#include "CameraEvents.h"
#include "CameraLink.h"
#include "CameraListModel.h"
#include "CameraNoticeBoard.h"
#include "CameraNoticeViewModel.h"
#include "CameraRoster.h"
#include "CameraSearch.h"
#include "CameraSettingsViewModel.h"
#include "CameraTuning.h"
#include "CameraViewModel.h"
#include "CameraWatch.h"
#include "CameraWiring.h"
#include "CaptureStore.h"
#include "CsvResultWriter.h"
#include "CurrentBasis.h"
#include "DatasetInspection.h"
#include "FolderSelection.h"
#include "FrameRouter.h"
#include "ICameraGateway.h"
#include "ICameraNetwork.h"
#include "IClock.h"
#include "ILogger.h"
#include "ImageFiles.h"
#include "ImageProvider.h"
#include "InspectionListModel.h"
#include "InspectionSession.h"
#include "InspectorViewModel.h"
#include "JobThread.h"
#include "LiveCapture.h"
#include "LogEvent.h"
#include "LogFile.h"
#include "Mode.h"
#include "NoticeViewModel.h"
#include "PresetFile.h"
#include "PresetShelf.h"
#include "ReferenceCreation.h"
#include "ReferenceFiles.h"
#include "ReferenceShelf.h"
#include "ReferenceViewModel.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SelectionViewModel.h"
#include "SetCapture.h"
#include "SetListModel.h"
#include "SetRecordFile.h"
#include "SettingsFile.h"
#include "SettingsKeeper.h"
#include "SharedCameraGateway.h"
#include "SpdLogger.h"
#include "Startup.h"
#include "SystemClock.h"
#include "VideoCellModel.h"
#include "VirtualLight.h"
#include "WorkspaceViewModel.h"

using namespace Qt::StringLiterals;

/** @brief Write the last few errors of a QML file, which tell why it cannot be used. */
static std::string DescribeErrors(const QList<QQmlError>& errors)
{
    // Qt tells what failed first and why it failed last, such as a module that is not installed.
    constexpr qsizetype MAXIMUM_ERRORS = 3;
    const QList<QQmlError> lastErrors = errors.last(std::min(MAXIMUM_ERRORS, errors.size()));
    QStringList texts;
    for (const QQmlError& error : lastErrors)
    {
        texts.append(error.toString());
    }

    return texts.join("; ").toStdString();
}

namespace
{
/**
 * @brief The parts of the camera workspace, put together. The cameras of the inspection workspace come from here too, because both share them.
 */
class CCameraWorkspace final
{
public:
    /**
     * @param network Reaches the cameras; must outlive this object.
     * @param folders Where the program keeps its files.
     * @param logFile Path of the log file, which the workspace names after an unexpected error.
     * @param clock Tells when a preset is saved and when a set is captured; must outlive this object.
     * @param logger Gets the lines of every part; must outlive this object.
     */
    CCameraWorkspace(ICameraNetwork& network, const AppFolders& folders, const std::filesystem::path& logFile, const IClock& clock, ILogger& logger)
        : m_logFile{logFile},
          m_notices{m_events, logger},
          m_presetFile{folders.program},
          m_captureStore{folders.captures},
          m_link{m_roster, m_notices, network, {.settings = m_events, .frames = m_frames}, logger},
          m_tuning{m_roster, m_presets, m_notices, clock, logger},
          m_setCapture{m_roster, m_notices, m_events, {.network = network, .store = m_captureStore, .records = m_setRecords, .clock = clock, .logger = logger}},
          m_gateway{network, m_roster, m_notices, logger},
          m_cameraThread{logger},
          m_linkThread{logger},
          m_settings{m_cameraThread, m_tuning, m_notices, m_events, logFile}
    {
    }

    /**
     * @brief Get the way to the cameras for the inspection workspace.
     * @return Gateway that shares the cameras with this workspace.
     */
    [[nodiscard]] ICameraGateway& GetGateway() noexcept
    {
        return m_gateway;
    }

    /**
     * @brief Make what `Main.qml` knows as `cameraDesk`, once.
     * @param cameras Searches for the cameras of both workspaces, for the first time only after this call; must outlive the view model.
     * @return The view model, never null, which must be destroyed before this object, but only after `Shutdown`.
     */
    [[nodiscard]] std::unique_ptr<CCameraDeskViewModel> CreateDesk(CCameraViewModel& cameras)
    {
        return std::make_unique<CCameraDeskViewModel>(
            m_cameraThread, m_linkThread,
            CameraDeskUseCases{.link = m_link, .roster = m_roster, .watch = m_watch, .tuning = m_tuning, .setCapture = m_setCapture, .notices = m_notices},
            CameraDeskParts{.events = m_events, .cameras = cameras, .list = m_list, .cells = m_cells, .settings = m_settings, .sets = m_sets, .notice = m_notice, .frames = m_frames},
            m_logFile);
    }

    /** @brief Stop the jobs of this workspace without waiting for their end. */
    void RequestStop() noexcept
    {
        m_cameraThread.RequestStop();
        m_linkThread.RequestStop();
    }

    /** @brief Wait until the last job of this workspace ended, which is the one that disconnects the cameras. */
    void Shutdown()
    {
        m_cameraThread.Shutdown();
        m_linkThread.Shutdown();
    }

private:
    const std::filesystem::path m_logFile;

    // Each member uses only those above it, which therefore live longer. The connected cameras are in the roster.
    CCameraEvents m_events;
    CFrameRouter m_frames;
    CCameraRoster m_roster{m_events};
    CCameraNoticeBoard m_notices;
    CPresetFile m_presetFile;
    CPresetShelf m_presets{m_presetFile};
    CCaptureStore m_captureStore;
    CSetRecordFile m_setRecords;

    CCameraLink m_link;
    CCameraTuning m_tuning;
    CCameraWatch m_watch{m_roster, m_notices, m_events};
    CSetCapture m_setCapture;
    CSharedCameraGateway m_gateway;

    CJobThread m_cameraThread; ///< Only for what takes a second at most, so that a person can change a camera while another one is being connected
    CJobThread m_linkThread;   ///< Only for what connects and disconnects cameras or captures sets with them
    CCameraListModel m_list{m_events};
    CVideoCellModel m_cells{m_events, m_frames};
    CCameraSettingsViewModel m_settings;
    CSetListModel m_sets{m_events};
    CCameraNoticeViewModel m_notice{m_events};
};

/**
 * @brief The parts of the program, put together. A `QGuiApplication` must live longer.
 */
class CInspectorProgram final
{
public:
    /**
     * @param folders Where the program keeps its files.
     * @param logFile Path of the log file, which the program names after an unexpected error.
     * @param clock Tells when images are captured, references are made and results are saved; must outlive this object.
     * @param logger Gets the lines of every part; must outlive this object.
     * @param pCameraNetwork Reaches the cameras, or `nullptr` in a program without the camera SDK, which has neither a camera workspace nor a live mode; must outlive this object.
     */
    CInspectorProgram(const AppFolders& folders, const std::filesystem::path& logFile, const IClock& clock, ILogger& logger, ICameraNetwork* pCameraNetwork)
        : m_clock{clock},
          m_logger{logger},
          m_pCameraWorkspace{pCameraNetwork != nullptr ? std::make_unique<CCameraWorkspace>(*pCameraNetwork, folders, logFile, clock, logger) : nullptr},
          m_referenceFiles{folders.program},
          m_settingsFile{folders.program},
          m_resultWriter{folders.results},
          m_captureStore{folders.captures},
          m_cameras{m_jobThread, m_searchThread, {.pSearch = m_pCameraSearch.get(), .settings = m_settings}, m_notice, logFile},
          m_reference{m_jobThread, m_referenceCreation, logFile},
          m_workspace{m_jobThread, m_settings, m_cameras, m_pCameraWorkspace != nullptr},
          m_inspector{
              m_jobThread,
              {
                  .startup = m_startup,
                  .folderSelection = m_folderSelection,
                  .datasetInspection = m_inspection,
                  .pLiveCapture = m_pLiveCapture.get(),
                  .datasetReinspection = m_reinspection,
                  .liveReinspection = m_liveReinspection,
                  .datasetExport = m_resultExport,
                  .liveExport = m_liveExport,
                  .settings = m_settings,
              },
              {.datasetList = m_list, .liveList = m_liveList, .selection = m_selection, .notice = m_notice, .cameras = m_cameras, .reference = m_reference, .workspace = m_workspace},
              m_pCameraWorkspace != nullptr,
              logFile,
          }
    {
    }

    ~CInspectorProgram()
    {
        // Every thread is stopped before the first one is waited for, because a search and a camera can each take seconds to end.
        if (m_pCameraWorkspace != nullptr)
        {
            m_pCameraDesk->BeginShutdown();
            m_pCameraWorkspace->RequestStop();
        }
        m_jobThread.RequestStop();
        m_searchThread.RequestStop();

        // The jobs use the objects of the window, so the last one has to end before those are gone.
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
        if (m_pCameraWorkspace != nullptr)
        {
            m_pCameraWorkspace->Shutdown();
        }
    }

    CInspectorProgram(const CInspectorProgram&) = delete;
    CInspectorProgram& operator=(const CInspectorProgram&) = delete;
    CInspectorProgram(CInspectorProgram&&) = delete;
    CInspectorProgram& operator=(CInspectorProgram&&) = delete;

    /**
     * @brief Show the window with what a person used the last time, and wait until it is closed.
     * @return Exit code of the program.
     * @throws std::runtime_error When the window cannot be made.
     */
    int Run()
    {
        m_engine.addImageProvider("inspection", std::make_unique<CImageProvider>(m_imageFiles, m_logger).release()); // The engine deletes it.
        m_engine.setInitialProperties({
            {"cameraDesk", QVariant::fromValue(m_pCameraDesk.get())},
            {"cameras", QVariant::fromValue(&m_cameras)},
            {"inspector", QVariant::fromValue(&m_inspector)},
            {"notice", QVariant::fromValue(&m_notice)},
            {"reference", QVariant::fromValue(&m_reference)},
            {"selection", QVariant::fromValue(&m_selection)},
            {"workspace", QVariant::fromValue(&m_workspace)},
        });
        LoadWindow();
        if (m_pCameraDesk != nullptr)
        {
            m_pCameraDesk->StartUp();
        }
        m_inspector.StartUp();
        return QGuiApplication::exec();
    }

private:
    /** @brief Make the window, or throw why that is not possible. */
    void LoadWindow()
    {
        QList<QQmlError> lastWarnings; // When the window cannot be made, Qt tells the errors last.
        const QObject receiver;        // Ends the connection together with this function.
        QObject::connect(&m_engine, &QQmlEngine::warnings, &receiver, [&lastWarnings](const QList<QQmlError>& warnings) { lastWarnings = warnings; });

        m_engine.loadFromModule("VisionInspector", "Main");
        if (m_engine.rootObjects().isEmpty())
        {
            throw std::runtime_error{"the window cannot be made: " + DescribeErrors(lastWarnings)};
        }
    }

    // Each member uses only those above it, which therefore live longer.
    const IClock& m_clock;
    ILogger& m_logger;
    const std::unique_ptr<CCameraWorkspace> m_pCameraWorkspace; ///< `nullptr` without the camera SDK
    const CImageFiles m_imageFiles;
    CReferenceFiles m_referenceFiles;
    CSettingsFile m_settingsFile;
    CCsvResultWriter m_resultWriter;
    CCaptureStore m_captureStore;
    CVirtualLight m_light;
    CInspectionListModel m_list;
    CInspectionListModel m_liveList;

    CSettingsKeeper m_settings{m_settingsFile, m_logger};
    CReferenceShelf m_references{m_referenceFiles, m_logger};
    CInspectionSession m_session{m_list};
    CInspectionSession m_liveSession{m_liveList};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};

    CStartup m_startup{m_settings, m_references, m_session, {.lister = m_imageFiles, .logger = m_logger}, m_pCameraWorkspace != nullptr};
    CFolderSelection m_folderSelection{m_imageFiles, m_session, m_settings, m_logger};
    CReferenceCreation m_referenceCreation{m_imageFiles, m_imageFiles, m_references, m_clock, m_logger};
    CDatasetInspection m_inspection{m_session, m_basis, m_imageFiles, m_logger};
    // Without the camera SDK there is neither of these two.
    const std::unique_ptr<CCameraSearch> m_pCameraSearch{m_pCameraWorkspace != nullptr ? std::make_unique<CCameraSearch>(m_pCameraWorkspace->GetGateway(), m_logger) : nullptr};
    const std::unique_ptr<CLiveCapture> m_pLiveCapture{m_pCameraWorkspace != nullptr ? std::make_unique<CLiveCapture>(m_liveSession, m_liveBasis, LiveCapturePorts{.camera = m_pCameraWorkspace->GetGateway(), .light = m_light, .store = m_captureStore, .clock = m_clock, .logger = m_logger}) : nullptr};
    CReinspection m_reinspection{m_session, m_basis, m_imageFiles, m_logger};
    CReinspection m_liveReinspection{m_liveSession, m_liveBasis, m_imageFiles, m_logger};
    CResultExport m_resultExport{m_session, m_resultWriter, m_clock, m_logger};
    CResultExport m_liveExport{m_liveSession, m_resultWriter, m_clock, m_logger};

    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger}; ///< Only for the search for cameras, so that an inspection can run meanwhile
    CSelectionViewModel m_selection{m_list};
    CNoticeViewModel m_notice;
    CCameraViewModel m_cameras;
    const std::unique_ptr<CCameraDeskViewModel> m_pCameraDesk{m_pCameraWorkspace != nullptr ? m_pCameraWorkspace->CreateDesk(m_cameras) : nullptr}; ///< `nullptr` without `m_pCameraWorkspace`
    CReferenceViewModel m_reference;
    CWorkspaceViewModel m_workspace;
    CInspectorViewModel m_inspector;
    QQmlApplicationEngine m_engine;
};
} // namespace

/** @brief Let Korean text be bold where it needs to be, which the default font of macOS does not do. */
static void AddKoreanFont()
{
    const QString koreanFont = u"Apple SD Gothic Neo"_s;
    if (!QFontDatabase::hasFamily(koreanFont)) // Only macOS has it.
    {
        return;
    }

    QFont font = QGuiApplication::font();
    font.setFamilies({font.family(), koreanFont});
    QGuiApplication::setFont(font);
}

/** @brief Be the program from its first log line to its last one, and return its exit code. */
static int RunProgram(int& argc, char** argv)
{
    const std::optional<AppFolders> folders = ResolveAppFolders();
    if (!folders)
    {
        std::cerr << "VisionInspector has no place for its files, because the environment variable HOME is not the full path of a folder.\n";
        return EXIT_FAILURE;
    }

    const CSystemClock clock;
    const CLogFile logFile{folders->logs, clock.Now()};
    CSpdLogger logger{logFile.GetLogger()};
    const std::unique_ptr<ICameraNetwork> pCameraNetwork = wiring::CreateCameraNetwork(logFile.GetLogger());
    LogEvent(logger, LogLevel::Info, "app_started", {{.key = "camera_sdk", .sValue = pCameraNetwork != nullptr ? "true" : "false"}});
    try
    {
        const QGuiApplication app{argc, argv};
        AddKoreanFont();
        // The object is gone after this line, so its last job has ended.
        const int iExitCode = CInspectorProgram{*folders, logFile.GetPath(), clock, logger, pCameraNetwork.get()}.Run();
        LogEvent(logger, LogLevel::Info, "app_stopped");
        return iExitCode;
    }
    catch (const std::exception& error)
    {
        LogEvent(logger, LogLevel::Error, "unexpected_error", {{.key = "cause", .sValue = error.what()}});
        LogEvent(logger, LogLevel::Info, "app_stopped");
        throw;
    }
}

int main(int argc, char* argv[])
{
    try
    {
        return RunProgram(argc, argv);
    }
    catch (const std::exception& error)
    {
        std::cerr << "VisionInspector ended because of an unexpected error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
