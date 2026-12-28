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
#include "CameraViewModel.h"
#include "CsvResultWriter.h"
#include "CurrentBasis.h"
#include "DatasetInspection.h"
#include "FolderSelection.h"
#include "IClock.h"
#include "ILogger.h"
#include "ImageFiles.h"
#include "ImageProvider.h"
#include "InspectionListModel.h"
#include "InspectionSession.h"
#include "InspectorViewModel.h"
#include "JobThread.h"
#include "LogEvent.h"
#include "LogFile.h"
#include "Mode.h"
#include "NoticeViewModel.h"
#include "ReferenceCreation.h"
#include "ReferenceFiles.h"
#include "ReferenceShelf.h"
#include "ReferenceViewModel.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SelectionViewModel.h"
#include "SettingsFile.h"
#include "SettingsKeeper.h"
#include "SpdLogger.h"
#include "Startup.h"
#include "SystemClock.h"

using namespace Qt::StringLiterals;

/** @brief Whether the program can use cameras. */
static constexpr bool CAMERA_SDK = false;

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
 * @brief The parts of the program, put together. A `QGuiApplication` must live longer.
 */
class CInspectorProgram final
{
public:
    /**
     * @param folders Where the program keeps its files.
     * @param logFile Path of the log file, which the program names after an unexpected error.
     * @param clock Tells when references are made and results are saved; must outlive this object.
     * @param logger Gets the lines of every part; must outlive this object.
     */
    CInspectorProgram(const AppFolders& folders, const std::filesystem::path& logFile, const IClock& clock, ILogger& logger)
        : m_clock{clock},
          m_logger{logger},
          m_referenceFiles{folders.program},
          m_settingsFile{folders.program},
          m_resultWriter{folders.results},
          m_cameras{m_jobThread, m_searchThread, {.pSearch = nullptr, .settings = m_settings}, m_notice, logFile},
          m_reference{m_jobThread, m_referenceCreation, logFile},
          m_inspector{
              m_jobThread,
              {
                  .startup = m_startup,
                  .folderSelection = m_folderSelection,
                  .datasetInspection = m_inspection,
                  .pLiveCapture = nullptr,
                  .datasetReinspection = m_reinspection,
                  .liveReinspection = m_liveReinspection,
                  .datasetExport = m_resultExport,
                  .liveExport = m_liveExport,
                  .settings = m_settings,
              },
              {.datasetList = m_list, .liveList = m_liveList, .selection = m_selection, .notice = m_notice, .cameras = m_cameras, .reference = m_reference},
              CAMERA_SDK,
              logFile,
          }
    {
    }

    ~CInspectorProgram()
    {
        // The jobs use the objects of the window, so the last one has to end before those are gone.
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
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
            {"cameras", QVariant::fromValue(&m_cameras)},
            {"inspector", QVariant::fromValue(&m_inspector)},
            {"notice", QVariant::fromValue(&m_notice)},
            {"reference", QVariant::fromValue(&m_reference)},
            {"selection", QVariant::fromValue(&m_selection)},
        });
        LoadWindow();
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
    const CImageFiles m_imageFiles;
    CReferenceFiles m_referenceFiles;
    CSettingsFile m_settingsFile;
    CCsvResultWriter m_resultWriter;
    CInspectionListModel m_list;
    CInspectionListModel m_liveList;

    CSettingsKeeper m_settings{m_settingsFile, m_logger};
    CReferenceShelf m_references{m_referenceFiles, m_logger};
    CInspectionSession m_session{m_list};
    CInspectionSession m_liveSession{m_liveList};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};

    CStartup m_startup{m_settings, m_references, m_session, {.lister = m_imageFiles, .logger = m_logger}, CAMERA_SDK};
    CFolderSelection m_folderSelection{m_imageFiles, m_session, m_settings, m_logger};
    CReferenceCreation m_referenceCreation{m_imageFiles, m_imageFiles, m_references, m_clock, m_logger};
    CDatasetInspection m_inspection{m_session, m_basis, m_imageFiles, m_logger};
    CReinspection m_reinspection{m_session, m_basis, m_imageFiles, m_logger};
    CReinspection m_liveReinspection{m_liveSession, m_liveBasis, m_imageFiles, m_logger};
    CResultExport m_resultExport{m_session, m_resultWriter, m_clock, m_logger};
    CResultExport m_liveExport{m_liveSession, m_resultWriter, m_clock, m_logger};

    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger}; ///< Only for the search for cameras, so that an inspection can run meanwhile
    CSelectionViewModel m_selection{m_list};
    CNoticeViewModel m_notice;
    CCameraViewModel m_cameras;
    CReferenceViewModel m_reference;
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
    LogEvent(logger, LogLevel::Info, "app_started", {{.key = "camera_sdk", .sValue = CAMERA_SDK ? "true" : "false"}});
    try
    {
        const QGuiApplication app{argc, argv};
        AddKoreanFont();
        // The object is gone after this line, so its last job has ended.
        const int iExitCode = CInspectorProgram{*folders, logFile.GetPath(), clock, logger}.Run();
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
