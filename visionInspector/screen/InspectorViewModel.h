#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <stop_token>
#include <vector>

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include "AllowedActions.h"
#include "ICaptureObserver.h"
#include "InspectionListModel.h"
#include "JobThread.h"
#include "Mode.h"
#include "Notice.h"
#include "NoticeViewModel.h"
#include "Sensitivity.h"

class CCameraViewModel;
class CDatasetInspection;
class CFolderSelection;
class CLiveCapture;
class CReferenceViewModel;
class CReinspection;
class CResultExport;
class CSelectionViewModel;
class CSettingsKeeper;
class CStartup;
class CWorkspaceViewModel;
struct CaptureOutcome;
struct FolderSelectionOutcome;
struct InspectionOutcome;
struct StartupOutcome;

/**
 * @brief What the buttons of the window run on the job thread. Nothing else may use these objects before that thread has ended.
 */
struct InspectorUseCases
{
    CStartup& startup;                     ///< Loads what was saved
    CFolderSelection& folderSelection;     ///< Fills the list of the dataset mode
    CDatasetInspection& datasetInspection; ///< Inspects that list
    CLiveCapture* pLiveCapture = nullptr;  ///< Fills the list of the live mode with images from a camera, or `nullptr` in a program without the camera SDK, which has no live mode
    CReinspection& datasetReinspection;    ///< Judges that list again
    CReinspection& liveReinspection;       ///< Judges the list of the live mode again
    CResultExport& datasetExport;          ///< Saves the results of the list of the dataset mode
    CResultExport& liveExport;             ///< Saves the results of the list of the live mode
    CSettingsKeeper& settings;             ///< Gets the mode and the sensitivity
};

/**
 * @brief The other parts of the window, which live on the thread of `CInspectorViewModel`.
 */
struct InspectorParts
{
    CInspectionListModel& datasetList; ///< List of the dataset mode
    CInspectionListModel& liveList;    ///< List of the live mode
    CSelectionViewModel& selection;    ///< Image that is shown large
    CNoticeViewModel& notice;          ///< Notice at the top
    CCameraViewModel& cameras;         ///< Cameras of the live mode, and the search for them
    CReferenceViewModel& reference;    ///< Reference, and the window that makes a new one
    CWorkspaceViewModel& workspace;    ///< Workspace that the window shows
};

/**
 * @brief The buttons of the window, and what the window tells about the work they started. What its jobs report shows later, on the thread of this object.
 */
class CInspectorViewModel final : public QObject, public ICaptureObserver
{
    Q_OBJECT
    QML_NAMED_ELEMENT(InspectorViewModel)
    QML_UNCREATABLE("InspectorViewModel is made in C++")
    Q_PROPERTY(bool liveMode READ IsLiveMode NOTIFY ModeChanged)
    Q_PROPERTY(bool cameraSdkAvailable READ IsCameraSdkAvailable CONSTANT)
    Q_PROPERTY(bool inspecting READ IsInspecting NOTIFY Changed)
    Q_PROPERTY(bool canChangeMode READ CanChangeMode NOTIFY Changed)
    Q_PROPERTY(bool canEnterLive READ CanEnterLive NOTIFY Changed)
    Q_PROPERTY(bool canSelectFolder READ CanSelectFolder NOTIFY Changed)
    Q_PROPERTY(bool canSelectCamera READ CanSelectCamera NOTIFY Changed)
    Q_PROPERTY(bool canStart READ CanStart NOTIFY Changed)
    Q_PROPERTY(bool canStop READ CanStop NOTIFY Changed)
    Q_PROPERTY(bool canChangeSettings READ CanChangeSettings NOTIFY Changed)
    Q_PROPERTY(bool canReinspect READ CanReinspect NOTIFY Changed)
    Q_PROPERTY(bool canSaveResults READ CanSaveResults NOTIFY Changed)
    Q_PROPERTY(QString datasetFolder READ GetDatasetFolder NOTIFY Changed)
    Q_PROPERTY(int sensitivity READ GetSensitivity NOTIFY Changed)
    Q_PROPERTY(int lowestSensitivity READ GetLowestSensitivity CONSTANT)
    Q_PROPERTY(int highestSensitivity READ GetHighestSensitivity CONSTANT)
    Q_PROPERTY(bool lightOn READ IsLightOn NOTIFY Changed)
    Q_PROPERTY(CInspectionListModel* list READ GetList NOTIFY ModeChanged)
    Q_PROPERTY(QString summaryText READ GetSummaryText NOTIFY Changed)
    Q_PROPERTY(QString caughtRateText READ GetCaughtRateText NOTIFY Changed)
    Q_PROPERTY(QString falseAlarmRateText READ GetFalseAlarmRateText NOTIFY Changed)
    Q_PROPERTY(QString ratesNoteText READ GetRatesNoteText NOTIFY Changed)
    Q_PROPERTY(QString statusText READ GetStatusText NOTIFY Changed)
    Q_PROPERTY(QString progressText READ GetProgressText NOTIFY Changed)
    Q_PROPERTY(bool quitPromptVisible READ IsQuitPromptVisible NOTIFY Changed)

public:
    /**
     * @param jobThread Runs the jobs of this object; must outlive this object, and end those jobs before this object is destroyed.
     * @param useCases What the jobs do; must outlive those jobs.
     * @param parts Other parts of the window; must outlive this object.
     * @param bCameraSdk Whether the program was built with the camera SDK, which the live mode needs.
     * @param logFile Full path of the log file, which the notice names after an unexpected error.
     */
    CInspectorViewModel(CJobThread& jobThread, const InspectorUseCases& useCases, const InspectorParts& parts, bool bCameraSdk, std::filesystem::path logFile);

    /**
     * @brief Start to load what a person used the last time; call it once.
     */
    void StartUp();

    /**
     * @brief Show the list and the reference of a mode, and remember the mode for the next start, if `CanChangeMode` and `CanEnterLive` allow it.
     * @param bLive Whether it is the live mode.
     */
    Q_INVOKABLE void SetLiveMode(bool bLive);

    /**
     * @brief Start to replace the list with the images of a folder, if `CanSelectFolder` allows it.
     * @param folder Address of a local folder.
     */
    Q_INVOKABLE void SelectFolder(const QUrl& folder);

    /**
     * @brief Change how strictly the next inspection judges, unless one runs.
     * @param iLevel Level from `CSensitivity::LOWEST` to `CSensitivity::HIGHEST`; another one changes nothing.
     */
    Q_INVOKABLE void SetSensitivity(int iLevel);

    /**
     * @brief Start to inspect the list of the dataset mode, going on where the inspection was stopped, or to fill the list of the live mode anew with the selected camera, if `CanStart` allows it.
     */
    Q_INVOKABLE void Start();

    /**
     * @brief End the inspection after the image that it is at, if one runs.
     */
    Q_INVOKABLE void Stop();

    /**
     * @brief Start to judge the inspected images again, if `CanReinspect` allows it.
     */
    Q_INVOKABLE void Reinspect();

    /**
     * @brief Start to save the results of the inspected images, if `CanSaveResults` allows it.
     */
    Q_INVOKABLE void SaveResults();

    /**
     * @brief Ask before the window closes, and stop what must not go on, for which the window waits until `ReadyToQuit`.
     * @return `true` when the window may close right away.
     */
    [[nodiscard]] Q_INVOKABLE bool RequestClose();

    /**
     * @brief End the running work and then tell `ReadyToQuit`, as the answer to the question whether to quit.
     */
    Q_INVOKABLE void ConfirmQuit();

    /**
     * @brief Take back the question whether to quit, and nothing else.
     */
    Q_INVOKABLE void KeepRunning();

    /**
     * @brief Tell whether the live mode is on the screen, in which the images come from a camera.
     */
    [[nodiscard]] bool IsLiveMode() const noexcept;

    /**
     * @brief Tell whether the program was built with the camera SDK.
     */
    [[nodiscard]] bool IsCameraSdkAvailable() const noexcept;

    /**
     * @brief Tell whether an inspection runs, from the press of its button until it ended.
     */
    [[nodiscard]] bool IsInspecting() const noexcept;

    /**
     * @brief Tell whether the mode can be changed.
     */
    [[nodiscard]] bool CanChangeMode() const noexcept;

    /**
     * @brief Tell whether the live mode can be chosen.
     */
    [[nodiscard]] bool CanEnterLive() const noexcept;

    /**
     * @brief Tell whether another image folder can be selected.
     */
    [[nodiscard]] bool CanSelectFolder() const noexcept;

    /**
     * @brief Tell whether a camera can be selected or searched for.
     */
    [[nodiscard]] bool CanSelectCamera() const noexcept;

    /**
     * @brief Tell whether an inspection can start, which needs a list that is not about to be replaced, and a camera in the live mode.
     */
    [[nodiscard]] bool CanStart() const noexcept;

    /**
     * @brief Tell whether there is an inspection to stop.
     */
    [[nodiscard]] bool CanStop() const noexcept;

    /**
     * @brief Tell whether the sensitivity and the reference can be changed.
     */
    [[nodiscard]] bool CanChangeSettings() const noexcept;

    /**
     * @brief Tell whether there are images to judge again, in a list that is not about to be replaced.
     */
    [[nodiscard]] bool CanReinspect() const noexcept;

    /**
     * @brief Tell whether there are results to save, in a list that is not about to be replaced.
     */
    [[nodiscard]] bool CanSaveResults() const noexcept;

    /**
     * @brief Get the image folder of the dataset mode.
     * @return Full path, or an empty text when no folder is selected.
     */
    [[nodiscard]] QString GetDatasetFolder() const;

    /**
     * @brief Get how strictly the next inspection judges.
     * @return Level from `CSensitivity::LOWEST` to `CSensitivity::HIGHEST`.
     */
    [[nodiscard]] int GetSensitivity() const noexcept;

    /**
     * @brief Get the least strict level that can be chosen.
     * @return `CSensitivity::LOWEST`.
     */
    [[nodiscard]] int GetLowestSensitivity() const noexcept;

    /**
     * @brief Get the strictest level that can be chosen.
     * @return `CSensitivity::HIGHEST`.
     */
    [[nodiscard]] int GetHighestSensitivity() const noexcept;

    /**
     * @brief Tell whether the light of the live mode is on, which it stays after a capture only when it could not be turned off.
     */
    [[nodiscard]] bool IsLightOn() const noexcept;

    /**
     * @brief Get the list to show.
     * @return List of the mode on the screen, which belongs to somebody else.
     */
    [[nodiscard]] CInspectionListModel* GetList() const noexcept;

    /**
     * @brief Get how many images the list has and how they were judged.
     * @return Text with the number of images and of each verdict that occurs.
     */
    [[nodiscard]] QString GetSummaryText() const;

    /**
     * @brief Get how many of the defective parts are NG.
     * @return Text with percent and numbers, or an empty text without such a rate.
     */
    [[nodiscard]] QString GetCaughtRateText() const;

    /**
     * @brief Get how many of the good parts are NG.
     * @return Text with percent and numbers, or an empty text without such a rate.
     */
    [[nodiscard]] QString GetFalseAlarmRateText() const;

    /**
     * @brief Get why there is no rate.
     * @return Text with the reason, which the live mode always has, or an empty text when there is a rate or nothing to calculate one from.
     */
    [[nodiscard]] QString GetRatesNoteText() const;

    /**
     * @brief Get what the program does now or did last.
     * @return Text for the left of the status line; with nothing to tell, it counts the cameras, asks for the image folder that is missing, or is empty.
     */
    [[nodiscard]] QString GetStatusText() const;

    /**
     * @brief Get how many images are done.
     * @return Text for the right of the status line, which the live mode always has, or an empty text without images.
     */
    [[nodiscard]] QString GetProgressText() const;

    /**
     * @brief Tell whether a person is being asked whether to quit.
     */
    [[nodiscard]] bool IsQuitPromptVisible() const noexcept;

    void OnCaptureStarted(const std::filesystem::path& folder) override;
    void OnLightChanged(bool bOn) override;

signals:
    /**
     * @brief Tell that another mode with its own list may be on the screen, before `Changed` tells about everything else.
     */
    void ModeChanged();

    /**
     * @brief Tell that something that this object shows may be different, except for the mode and which list it is.
     */
    void Changed();

    /**
     * @brief Ask for the window that chooses an image folder.
     */
    void FolderDialogRequested();

    /**
     * @brief Ask for the window that makes a reference.
     */
    void ReferenceDialogRequested();

    /**
     * @brief Tell that the work ended that had to end before the program does.
     */
    void ReadyToQuit();

private:
    /**
     * @brief How far the images were judged again.
     */
    struct Progress
    {
        size_t done = 0;  ///< Images that were judged again
        size_t total = 0; ///< All images to judge again
    };

    /** @brief Do something later on the thread of this object, in the order of the calls, which may come from any thread. */
    void QueueOnScreen(std::function<void()> show);

    /** @brief Post a job, and tell a person when it fails unexpectedly, after `onFailed` ended what the job was doing. */
    std::stop_source PostJob(CJobThread::Job job, std::function<void()> onFailed);

    /** @brief Post a job that is an inspection until `EndInspection` is called, and show what it does. */
    void BeginInspection(const QString& status, CJobThread::Job job);

    /** @brief Forget the inspection that ended, and quit if somebody waits for that. */
    void EndInspection(const QString& status);

    /** @brief Post a job that is about to replace the list until `EndListChange` is called. */
    void BeginListChange(CJobThread::Job job);

    /** @brief Let the list be used again, unless another change of it waits. */
    void EndListChange();

    /** @brief Start to inspect the list of the dataset mode. */
    void InspectDataset();

    /** @brief Start to capture images with the selected camera and to inspect them. */
    void CaptureImages();

    /** @brief Put a mode on the screen, with nothing left there that was about the other one. */
    void ShowMode(Mode mode);

    /** @brief Tell what came of a job for a mode, now or as soon as that mode is on the screen. */
    void TellInMode(Mode mode, std::function<void()> tell);

    /** @brief Tell that the reference of the mode on the screen could not be read, unless somebody knows or there is a new one. */
    void TellUnreadableReference();

    /** @brief Show with what the program starts, unless it already ends again. */
    void FinishStartUp(const std::optional<StartupOutcome>& outcome);

    /** @brief Tell about the problems that the start of the program found. */
    void ShowStartProblems(const StartupOutcome& outcome);

    /** @brief Show what came of the selection of a folder. */
    void FinishFolderSelection(const std::filesystem::path& folder, const FolderSelectionOutcome& outcome);

    /** @brief Show how an inspection ended. */
    void FinishStart(const InspectionOutcome& outcome);

    /** @brief Show how a capture ended. */
    void FinishCapture(const CaptureOutcome& outcome);

    /** @brief Show how the repeated judgement ended. */
    void FinishReinspection(bool bCompleted);

    /** @brief Show where the results were saved, or that they were not. */
    void FinishSaving(const std::expected<std::filesystem::path, Notice>& result);

    /** @brief Do what the button of a notice asks for. */
    void OnNoticeAction(NoticeAction action);

    /** @brief Show that a search for cameras began or ended, or that another camera is selected. */
    void OnCamerasChanged();

    /** @brief Show that somebody cancelled a reference, and quit if somebody waits for that. */
    void OnCreatingChanged();

    /** @brief Show that there is a new reference. */
    void OnReferenceCreated(const QString& status);

    /** @brief Tell that the program can end, if somebody waits for that and nothing runs any more. */
    void QuitWhenIdle();

    /** @brief Show another text in the status line, together with everything else that changed. */
    void ShowStatus(const QString& text);

    /** @brief Write that the inspection was stopped, and where its images are saved if it has a folder. */
    [[nodiscard]] QString GetStoppedText() const;

    /** @brief Get the mode on the screen. */
    [[nodiscard]] Mode GetMode() const noexcept;

    /** @brief Decide which buttons can be pressed now. */
    [[nodiscard]] AllowedActions GetAllowed() const noexcept;

    CJobThread& m_jobThread;
    const InspectorUseCases m_useCases; ///< Only for the job thread
    const InspectorParts m_parts;
    const bool m_bCameraSdk;
    const std::filesystem::path m_logFile;
    std::optional<Mode> m_mode;                       ///< Nothing until it was loaded or a person chose one
    std::vector<std::function<void()>> m_waitingNews; ///< What jobs for the mode that is not on the screen have to tell, in their order
    std::set<Mode> m_untoldReferences;                ///< Modes whose reference could not be read at the start, which nobody was told
    QString m_datasetFolder;
    std::optional<CSensitivity> m_sensitivity;        ///< Nothing until it was loaded or a person chose one
    std::optional<std::stop_source> m_inspectionStop; ///< Stops the running inspection only; there is one only while an inspection runs
    std::optional<Progress> m_reinspectionProgress;   ///< There is one only while images are judged again
    QString m_captureFolder;                          ///< Where the images of the running capture are saved; empty until that folder exists
    int m_iListChanges = 0;                           ///< Jobs that are about to replace the list
    QString m_statusText;                             ///< Empty until something is done in the mode on the screen
    bool m_bLightOn = false;
    bool m_bQuitPromptVisible = false;
    bool m_bQuitting = false; ///< The program ends as soon as nothing runs any more
};
