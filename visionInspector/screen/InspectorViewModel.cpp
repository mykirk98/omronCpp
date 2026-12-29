#include "InspectorViewModel.h"

#include <cmath>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <utility>
#include <variant>

#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <Qt>

#include "AllowedActions.h"
#include "CameraDescriptor.h"
#include "CameraViewModel.h"
#include "DatasetInspection.h"
#include "FolderSelection.h"
#include "InspectionListModel.h"
#include "JobThread.h"
#include "LiveCapture.h"
#include "Mode.h"
#include "Notice.h"
#include "NoticeViewModel.h"
#include "PathText.h"
#include "Progress.h"
#include "ReferenceViewModel.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SelectionViewModel.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "Startup.h"
#include "Summary.h"
#include "WorkspaceViewModel.h"

using namespace Qt::StringLiterals;

/** @brief Write a rate as whole percent and with its numbers, or an empty text when there is none. */
static QString GetRateText(const std::optional<Rate>& rate)
{
    if (!rate)
    {
        return {};
    }

    const long lPercent = std::lround(100.0 * static_cast<double>(rate->count) / static_cast<double>(rate->total));
    return u"%1% (%2/%3)"_s.arg(lPercent).arg(rate->count).arg(rate->total);
}

/** @brief Write how many images of all are done. */
static QString GetCountText(size_t done, size_t total)
{
    return u"%1 / %2"_s.arg(done).arg(total);
}

/** @brief Write how many images a camera has captured. */
static QString GetCapturedText(const Summary& summary)
{
    return u"찍은 이미지 %1장"_s.arg(summary.imageCount);
}

/** @brief Write what a person can do to get new verdicts for the images that were inspected. */
static QString GetReinspectHint()
{
    return u"「다시 검사」를 누르면 지금 목록을 판정합니다."_s;
}

CInspectorViewModel::CInspectorViewModel(CJobThread& jobThread, const InspectorUseCases& useCases, const InspectorParts& parts, bool bCameraSdk, std::filesystem::path logFile)
    : m_jobThread{jobThread},
      m_useCases{useCases},
      m_parts{parts},
      m_bCameraSdk{bCameraSdk},
      m_logFile{std::move(logFile)}
{
    for (const CInspectionListModel* const pList : {&m_parts.datasetList, &m_parts.liveList})
    {
        connect(pList, &CInspectionListModel::ListReplaced, this, &CInspectorViewModel::Changed);
        connect(pList, &CInspectionListModel::ItemsAppended, this, &CInspectorViewModel::Changed);
        connect(pList, &CInspectionListModel::ItemsJudged, this, &CInspectorViewModel::Changed);
    }

    connect(&m_parts.cameras, &CCameraViewModel::Changed, this, &CInspectorViewModel::OnCamerasChanged);
    connect(&m_parts.reference, &CReferenceViewModel::InfoChanged, this, &CInspectorViewModel::Changed);
    connect(&m_parts.reference, &CReferenceViewModel::CreatingChanged, this, &CInspectorViewModel::OnCreatingChanged);
    connect(&m_parts.reference, &CReferenceViewModel::Created, this, &CInspectorViewModel::OnReferenceCreated);
    connect(&m_parts.notice, &CNoticeViewModel::ActionRequested, this, &CInspectorViewModel::OnNoticeAction);
}

// The jobs below run on the job thread. They touch no member that changes and only queue copies, which Qt hands over in
// their order and drops when this object is destroyed first.

void CInspectorViewModel::StartUp()
{
    BeginListChange([this](const std::stop_token& stopToken) {
        const std::optional<StartupOutcome> outcome = m_useCases.startup.Run(stopToken);
        QueueOnScreen([this, outcome] { FinishStartUp(outcome); });
    });
}

void CInspectorViewModel::SetLiveMode(bool bLive)
{
    const Mode mode = bLive ? Mode::Live : Mode::Dataset;
    const bool bAllowed = bLive ? CanEnterLive() : CanChangeMode();
    if (!bAllowed || mode == m_mode)
    {
        return;
    }

    PostJob([this, mode](const std::stop_token&) { m_useCases.settings.SetMode(mode); }, [] {});
    ShowMode(mode);
}

void CInspectorViewModel::SelectFolder(const QUrl& folder)
{
    if (!CanSelectFolder())
    {
        return;
    }

    const std::filesystem::path path = GetPath(folder);
    BeginListChange([this, path](const std::stop_token& stopToken) {
        const FolderSelectionOutcome outcome = m_useCases.folderSelection.Run(path, stopToken);
        QueueOnScreen([this, path, outcome] { FinishFolderSelection(path, outcome); });
    });
}

void CInspectorViewModel::SetSensitivity(int iLevel)
{
    const std::optional<CSensitivity> sensitivity = CSensitivity::FromLevel(iLevel);
    if (!CanChangeSettings() || !sensitivity || sensitivity == m_sensitivity)
    {
        return;
    }

    m_sensitivity = sensitivity;
    PostJob([this, value = *sensitivity](const std::stop_token&) { m_useCases.settings.SetSensitivity(value); }, [] {});
    if (GetList()->GetSummary().inspectedCount > 0)
    {
        // The text before may say that the inspection goes on, but with another sensitivity it starts over.
        const QString status = u"민감도 %1"_s.arg(iLevel);
        m_statusText = CanReinspect() ? status + u" · "_s + GetReinspectHint() : status;
    }

    emit Changed();
}

void CInspectorViewModel::Start()
{
    if (!CanStart() || m_bQuitting)
    {
        return;
    }

    m_parts.notice.Clear();
    m_parts.selection.FollowLatest();
    if (IsLiveMode())
    {
        CaptureImages();
    }
    else
    {
        InspectDataset();
    }
}

void CInspectorViewModel::Stop()
{
    if (m_inspectionStop)
    {
        m_inspectionStop->request_stop();
    }
}

void CInspectorViewModel::Reinspect()
{
    if (!CanReinspect() || m_bQuitting)
    {
        return;
    }

    m_parts.notice.Clear();
    m_reinspectionProgress = Progress{.done = 0, .total = GetList()->GetSummary().inspectedCount};
    BeginInspection(u"검사 중"_s, [this, mode = GetMode()](const std::stop_token& stopToken) {
        const ProgressCallback onProgress = [this](size_t done, size_t total) {
            QueueOnScreen([this, done, total] {
                m_reinspectionProgress = Progress{.done = done, .total = total};
                emit Changed();
            });
        };
        CReinspection& reinspection = mode == Mode::Live ? m_useCases.liveReinspection : m_useCases.datasetReinspection;
        const bool bCompleted = reinspection.Run(onProgress, stopToken);
        QueueOnScreen([this, bCompleted] { FinishReinspection(bCompleted); });
    });
}

void CInspectorViewModel::SaveResults()
{
    if (!CanSaveResults())
    {
        return;
    }

    const CJobThread::Job job = [this, mode = GetMode()](const std::stop_token&) {
        CResultExport& resultExport = mode == Mode::Live ? m_useCases.liveExport : m_useCases.datasetExport;
        const std::expected<std::filesystem::path, Notice> result = resultExport.Run();
        QueueOnScreen([this, mode, result] { TellInMode(mode, [this, result] { FinishSaving(result); }); });
    };
    PostJob(job, [] {});
}

bool CInspectorViewModel::RequestClose()
{
    if (IsInspecting())
    {
        // Somebody who already answered is not asked again.
        m_bQuitPromptVisible = !m_bQuitting;
        emit Changed();
        return false;
    }

    if (m_parts.reference.IsCreating())
    {
        m_bQuitting = true;
        m_parts.reference.Cancel();
        return false;
    }

    return true;
}

void CInspectorViewModel::ConfirmQuit()
{
    m_bQuitPromptVisible = false;
    m_bQuitting = true;
    emit Changed();

    Stop();
    m_parts.reference.Cancel();
    // The inspection may have ended while the question was open.
    QuitWhenIdle();
}

void CInspectorViewModel::KeepRunning()
{
    m_bQuitPromptVisible = false;
    emit Changed();
}

bool CInspectorViewModel::IsLiveMode() const noexcept
{
    return GetMode() == Mode::Live;
}

bool CInspectorViewModel::IsCameraSdkAvailable() const noexcept
{
    return m_bCameraSdk;
}

bool CInspectorViewModel::IsInspecting() const noexcept
{
    return m_inspectionStop.has_value();
}

bool CInspectorViewModel::CanChangeMode() const noexcept
{
    return GetAllowed().bChangeMode;
}

bool CInspectorViewModel::CanEnterLive() const noexcept
{
    return GetAllowed().bEnterLive;
}

bool CInspectorViewModel::CanSelectFolder() const noexcept
{
    return GetAllowed().bSelectFolder;
}

bool CInspectorViewModel::CanSelectCamera() const noexcept
{
    return GetAllowed().bSelectCamera;
}

bool CInspectorViewModel::CanStart() const noexcept
{
    return GetAllowed().bStart;
}

bool CInspectorViewModel::CanStop() const noexcept
{
    return GetAllowed().bStop;
}

bool CInspectorViewModel::CanChangeSettings() const noexcept
{
    return GetAllowed().bChangeSettings;
}

bool CInspectorViewModel::CanReinspect() const noexcept
{
    return GetAllowed().bReinspect;
}

bool CInspectorViewModel::CanSaveResults() const noexcept
{
    return GetAllowed().bSaveResults;
}

QString CInspectorViewModel::GetDatasetFolder() const
{
    return m_datasetFolder;
}

int CInspectorViewModel::GetSensitivity() const noexcept
{
    return m_sensitivity.value_or(CSensitivity{}).GetLevel();
}

int CInspectorViewModel::GetLowestSensitivity() const noexcept
{
    return CSensitivity::LOWEST;
}

int CInspectorViewModel::GetHighestSensitivity() const noexcept
{
    return CSensitivity::HIGHEST;
}

CInspectionListModel* CInspectorViewModel::GetList() const noexcept
{
    return IsLiveMode() ? &m_parts.liveList : &m_parts.datasetList;
}

QString CInspectorViewModel::GetSummaryText() const
{
    const Summary& summary = GetList()->GetSummary();
    QString text = IsLiveMode() ? GetCapturedText(summary) : u"이미지 %1장 · 검사함 %2장"_s.arg(summary.imageCount).arg(summary.inspectedCount);
    if (summary.okCount + summary.ngCount > 0)
    {
        text += u" · OK %1 · NG %2"_s.arg(summary.okCount).arg(summary.ngCount);
    }

    if (summary.notJudgedCount > 0)
    {
        text += u" · 판정 안 함 %1"_s.arg(summary.notJudgedCount);
    }

    if (summary.unreadableCount > 0)
    {
        text += u" · 읽지 못함 %1"_s.arg(summary.unreadableCount);
    }

    return text;
}

QString CInspectorViewModel::GetCaughtRateText() const
{
    return GetRateText(GetList()->GetSummary().caught);
}

QString CInspectorViewModel::GetFalseAlarmRateText() const
{
    return GetRateText(GetList()->GetSummary().falseAlarm);
}

QString CInspectorViewModel::GetRatesNoteText() const
{
    const QString truthUnknown = u"정답을 알 수 없어 비율은 계산하지 않습니다"_s;
    if (IsLiveMode())
    {
        return truthUnknown;
    }

    const Summary& summary = GetList()->GetSummary();
    const bool bAnyRead = summary.inspectedCount > summary.unreadableCount;
    if (summary.caught || summary.falseAlarm || !bAnyRead)
    {
        return {};
    }

    return summary.withoutReferenceCount > 0 ? u"검사 기준이 없어 비율을 계산하지 않습니다"_s : truthUnknown;
}

QString CInspectorViewModel::GetStatusText() const
{
    if (!m_statusText.isEmpty())
    {
        return m_statusText;
    }

    if (IsLiveMode())
    {
        const QStringList cameras = m_parts.cameras.GetNames();
        return cameras.isEmpty() ? QString{} : u"카메라 %1대를 찾았습니다."_s.arg(cameras.size());
    }

    const bool bFolderNeeded = m_iListChanges == 0 && m_parts.datasetList.GetItems().empty();
    return bFolderNeeded ? u"이미지 폴더를 고르면 시작할 수 있습니다."_s : QString{};
}

QString CInspectorViewModel::GetProgressText() const
{
    if (m_reinspectionProgress)
    {
        return GetCountText(m_reinspectionProgress->done, m_reinspectionProgress->total);
    }

    const Summary& summary = GetList()->GetSummary();
    if (IsLiveMode())
    {
        return GetCapturedText(summary);
    }

    return summary.imageCount > 0 ? GetCountText(summary.inspectedCount, summary.imageCount) : QString{};
}

bool CInspectorViewModel::IsQuitPromptVisible() const noexcept
{
    return m_bQuitPromptVisible;
}

bool CInspectorViewModel::IsLightOn() const noexcept
{
    return m_bLightOn;
}

// The capture calls the two functions below on the job thread.

void CInspectorViewModel::OnCaptureStarted(const std::filesystem::path& folder)
{
    QueueOnScreen([this, folder] {
        m_captureFolder = GetPathText(folder);
        ShowStatus(u"촬영 중 · 이미지 저장: %1"_s.arg(m_captureFolder));
    });
}

void CInspectorViewModel::OnLightChanged(bool bOn)
{
    QueueOnScreen([this, bOn] {
        m_bLightOn = bOn;
        emit Changed();
    });
}

void CInspectorViewModel::QueueOnScreen(std::function<void()> show)
{
    QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
}

std::stop_source CInspectorViewModel::PostJob(CJobThread::Job job, std::function<void()> onFailed)
{
    const auto showFailure = [this, onFailed = std::move(onFailed)] {
        onFailed();
        m_parts.notice.Show(UnexpectedError{.logFile = m_logFile});
    };
    return m_jobThread.Post(std::move(job), [this, showFailure] { QueueOnScreen(showFailure); });
}

void CInspectorViewModel::BeginInspection(const QString& status, CJobThread::Job job)
{
    m_inspectionStop = PostJob(std::move(job), [this] { EndInspection(GetStoppedText()); });
    m_parts.cameras.SetInspecting(true);
    ShowStatus(status);
}

void CInspectorViewModel::EndInspection(const QString& status)
{
    m_inspectionStop.reset();
    m_parts.cameras.SetInspecting(false);
    m_reinspectionProgress.reset();
    m_captureFolder.clear();
    ShowStatus(status);
    QuitWhenIdle();
}

void CInspectorViewModel::BeginListChange(CJobThread::Job job)
{
    ++m_iListChanges;
    PostJob(std::move(job), [this] { EndListChange(); });
    emit Changed();
}

void CInspectorViewModel::EndListChange()
{
    --m_iListChanges;
    emit Changed();
}

void CInspectorViewModel::InspectDataset()
{
    BeginInspection(u"검사 중"_s, [this](const std::stop_token& stopToken) {
        const InspectionOutcome outcome = m_useCases.datasetInspection.Run(stopToken);
        QueueOnScreen([this, outcome] { FinishStart(outcome); });
    });
}

void CInspectorViewModel::CaptureImages()
{
    // The search may have selected the camera, but now a person uses it, so the next start and the next search select it too.
    m_parts.cameras.Select(m_parts.cameras.GetSelectedIndex());
    BeginInspection(u"카메라에 연결하는 중"_s, [this, camera = m_parts.cameras.GetSelected().value()](const std::stop_token& stopToken) {
        const CaptureOutcome outcome = m_useCases.pLiveCapture->Run(camera, *this, stopToken);
        QueueOnScreen([this, outcome] { FinishCapture(outcome); });
    });
}

void CInspectorViewModel::ShowMode(Mode mode)
{
    m_mode = mode;
    // The window needs the other list before an image in it is selected.
    emit ModeChanged();
    m_parts.selection.SetList(GetList());
    m_parts.reference.SetMode(mode);
    m_parts.cameras.SetLiveMode(IsLiveMode());

    m_parts.notice.Clear();
    for (const std::function<void()>& tell : std::exchange(m_waitingNews, {}))
    {
        tell();
    }

    TellUnreadableReference();
    // This also removes what the news above wrote into the status line.
    ShowStatus({});
}

void CInspectorViewModel::TellInMode(Mode mode, std::function<void()> tell)
{
    if (mode == GetMode())
    {
        tell();
    }
    else
    {
        m_waitingNews.push_back(std::move(tell));
    }
}

void CInspectorViewModel::TellUnreadableReference()
{
    const bool bUntold = m_untoldReferences.erase(GetMode()) > 0;
    if (bUntold && !m_parts.reference.Exists())
    {
        m_parts.notice.Show(ReferenceUnreadable{.mode = GetMode()});
    }
}

void CInspectorViewModel::FinishStartUp(const std::optional<StartupOutcome>& outcome)
{
    if (outcome)
    {
        m_datasetFolder = outcome->settings.datasetFolder ? GetPathText(*outcome->settings.datasetFolder) : QString{};
        if (!m_sensitivity)
        {
            m_sensitivity = outcome->settings.sensitivity;
        }

        m_parts.reference.SetInfo(Mode::Dataset, outcome->datasetReference);
        m_parts.reference.SetInfo(Mode::Live, outcome->liveReference);
        m_parts.cameras.SetLastSerial(outcome->settings.cameraSerial);
        // A person may have chosen a mode already, and what the window tells since then stays.
        if (!m_mode)
        {
            ShowMode(outcome->settings.mode);
        }

        ShowStartProblems(*outcome);
        m_parts.workspace.ShowAtStart(outcome->workspace);
    }

    EndListChange();
}

void CInspectorViewModel::ShowStartProblems(const StartupOutcome& outcome)
{
    for (const Notice& notice : outcome.notices)
    {
        // A person may have changed the mode since the start began.
        if (const ReferenceUnreadable* const pUnreadable = std::get_if<ReferenceUnreadable>(&notice))
        {
            m_untoldReferences.insert(pUnreadable->mode);
        }
        else
        {
            m_parts.notice.Show(notice);
        }
    }

    if (outcome.bOtherReferenceUnreadable)
    {
        m_untoldReferences.insert(outcome.settings.mode == Mode::Dataset ? Mode::Live : Mode::Dataset);
    }

    TellUnreadableReference();
}

void CInspectorViewModel::FinishFolderSelection(const std::filesystem::path& folder, const FolderSelectionOutcome& outcome)
{
    if (outcome.imageCount)
    {
        m_datasetFolder = GetPathText(folder);
    }

    TellInMode(Mode::Dataset, [this, outcome] {
        if (outcome.imageCount)
        {
            // It may be about the list that is gone now.
            m_parts.notice.Clear();
            m_statusText = u"이미지 %1장을 찾았습니다."_s.arg(*outcome.imageCount);
        }

        if (outcome.notice)
        {
            m_parts.notice.Show(*outcome.notice);
        }
    });
    EndListChange();
}

void CInspectorViewModel::FinishStart(const InspectionOutcome& outcome)
{
    if (outcome.notice)
    {
        m_parts.notice.Show(*outcome.notice);
    }

    EndInspection(outcome.bCompleted ? u"검사를 마쳤습니다."_s : u"멈췄습니다. 「시작」을 누르면 이어서 검사합니다."_s);
}

void CInspectorViewModel::FinishCapture(const CaptureOutcome& outcome)
{
    if (outcome.notice)
    {
        m_parts.notice.Show(*outcome.notice);
    }

    EndInspection(GetStoppedText());
}

void CInspectorViewModel::FinishReinspection(bool bCompleted)
{
    const size_t imageCount = GetList()->GetSummary().inspectedCount;
    EndInspection(bCompleted ? u"%1장을 다시 검사했습니다 · 민감도 %2"_s.arg(imageCount).arg(GetSensitivity()) : u"멈췄습니다."_s);
}

void CInspectorViewModel::FinishSaving(const std::expected<std::filesystem::path, Notice>& result)
{
    if (!result)
    {
        m_parts.notice.Show(result.error());
        return;
    }

    m_parts.notice.ClearResultNotSaved();
    ShowStatus(u"결과를 저장했습니다: %1"_s.arg(GetPathText(*result)));
}

void CInspectorViewModel::OnNoticeAction(NoticeAction action)
{
    switch (action)
    {
    case NoticeAction::SelectFolder:
        // Only the dataset mode has a folder, but its folder can be missing at a start in the live mode.
        SetLiveMode(false);
        emit FolderDialogRequested();
        break;
    case NoticeAction::CreateReference:
        emit ReferenceDialogRequested();
        break;
    case NoticeAction::ShowInList:
        m_parts.selection.SelectFirstUnreadable();
        break;
    case NoticeAction::SaveAgain:
        SaveResults();
        break;
    case NoticeAction::FindCameras:
        if (CanSelectCamera())
        {
            m_parts.cameras.Find();
        }
        break;
    case NoticeAction::Restart: // Only notices about a capture ask for this.
        Start();
        break;
    case NoticeAction::Close:
        break;
    }
}

void CInspectorViewModel::OnCamerasChanged()
{
    // From the beginning of a search on, the status line of the live mode is there for what it finds.
    // The camera workspace can also search in the dataset mode and during an inspection, which go on telling what they do.
    if (IsLiveMode() && !IsInspecting() && m_parts.cameras.IsSearching())
    {
        m_statusText.clear();
    }

    emit Changed();
}

void CInspectorViewModel::OnCreatingChanged()
{
    // Without a problem in its window, somebody cancelled the reference. If it was made all the same, `Created` follows and tells so.
    if (!m_parts.reference.IsCreating() && m_parts.reference.GetErrorText().isEmpty())
    {
        ShowStatus(u"검사 기준 만들기를 취소했습니다. 전에 쓰던 검사 기준은 그대로입니다."_s);
    }

    QuitWhenIdle();
}

void CInspectorViewModel::OnReferenceCreated(const QString& status)
{
    m_parts.notice.ClearReferenceUnreadable(GetMode());
    ShowStatus(CanReinspect() ? status + u" "_s + GetReinspectHint() : status);
}

void CInspectorViewModel::QuitWhenIdle()
{
    if (m_bQuitting && !IsInspecting() && !m_parts.reference.IsCreating())
    {
        emit ReadyToQuit();
    }
}

void CInspectorViewModel::ShowStatus(const QString& text)
{
    m_statusText = text;
    emit Changed();
}

QString CInspectorViewModel::GetStoppedText() const
{
    return m_captureFolder.isEmpty() ? u"멈췄습니다."_s : u"멈췄습니다. 이미지 저장: %1"_s.arg(m_captureFolder);
}

Mode CInspectorViewModel::GetMode() const noexcept
{
    return m_mode.value_or(Mode::Dataset);
}

AllowedActions CInspectorViewModel::GetAllowed() const noexcept
{
    const Mode mode = GetMode();
    const Summary& summary = GetList()->GetSummary();
    // A job that needs the list would run after the one that replaces it, and find other images than those on the screen.
    // A capture would wait for that one too.
    const bool bListStays = m_iListChanges == 0;

    return GetAllowedActions({
        .mode = mode,
        .bCameraSdk = m_bCameraSdk,
        .bInspecting = IsInspecting(),
        .bSearching = m_parts.cameras.IsSearching(),
        .bCameraSelected = bListStays && m_parts.cameras.GetSelectedIndex() >= 0,
        .bReference = m_parts.reference.Has(mode),
        .imageCount = bListStays ? summary.imageCount : 0,
        .inspectedCount = bListStays ? summary.inspectedCount : 0,
    });
}
