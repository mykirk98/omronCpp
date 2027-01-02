#include "CameraDeskViewModel.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <Qt>

#include "CameraActions.h"
#include "CameraEvents.h"
#include "CameraLink.h"
#include "CameraListModel.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraNoticeViewModel.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSettingsViewModel.h"
#include "CameraStatus.h"
#include "CameraTuning.h"
#include "CameraViewModel.h"
#include "CameraWatch.h"
#include "FrameRouter.h"
#include "JobThread.h"
#include "Notice.h"
#include "PathText.h"
#include "SetCapture.h"
#include "SetListModel.h"
#include "VideoCellModel.h"

using namespace Qt::StringLiterals;

/** @brief Share of the speed of its link above which a port is almost full. */
static constexpr double HIGH_SHARE = 0.85;

/** @brief Write a speed as a whole number of Mbit/s. */
static QString GetSpeedText(double megabitsPerSecond)
{
    return QString::number(megabitsPerSecond, 'f', 0);
}

/** @brief Write what QML shows of a port. */
static QVariantMap DescribeLoad(const PortLoad& port)
{
    const QString loadText = u"포트 %1 · %2"_s.arg(QString::number(port.iPortNumber), GetSpeedText(port.megabitsPerSecond));
    if (!port.limitMegabitsPerSecond)
    {
        return {{u"text"_s, loadText + u" Mbps"}, {u"share"_s, 0.0}, {u"high"_s, false}, {u"limited"_s, false}};
    }

    const double share = port.megabitsPerSecond / *port.limitMegabitsPerSecond;
    return {{u"text"_s, u"%1 / %2 Mbps"_s.arg(loadText, GetSpeedText(*port.limitMegabitsPerSecond))}, {u"share"_s, std::min(share, 1.0)}, {u"high"_s, share > HIGH_SHARE}, {u"limited"_s, true}};
}

/** @brief Count the checked cameras that are doing something. */
static size_t CountChecked(const std::vector<CameraRow>& rows, CameraStatus status)
{
    return static_cast<size_t>(std::ranges::count_if(rows, [status](const CameraRow& row) { return row.bChecked && row.status == status; }));
}

CCameraDeskViewModel::CCameraDeskViewModel(CJobThread& cameraThread, CJobThread& linkThread, const CameraDeskUseCases& useCases, const CameraDeskParts& parts, std::filesystem::path logFile)
    : m_cameraThread{cameraThread},
      m_linkThread{linkThread},
      m_useCases{useCases},
      m_parts{parts},
      m_logFile{std::move(logFile)}
{
    m_workTimer.setInterval(WORK_INTERVAL);
    connect(&m_workTimer, &QTimer::timeout, this, [this] {
        Watch();
        Settle();
    });
    connect(&m_parts.cameras, &CCameraViewModel::Changed, this, &CCameraDeskViewModel::ShowSearch);
    connect(&m_parts.cameras, &CCameraViewModel::SearchFailed, this, [this] { PostJob([this] { ShowUnexpectedError(); }, [] {}); });
    connect(&m_parts.events, &CCameraEvents::RosterChanged, this, &CCameraDeskViewModel::ShowRows);
    connect(&m_parts.events, &CCameraEvents::StatsChanged, this, [this](const std::vector<CameraStats>&, const std::vector<PortLoad>& ports) { ShowLoads(ports); });
    // m_parts.settings was made first, so it hears first that a capture is over and sends the values that it held back. The
    // frame rates are halved after that.
    connect(&m_parts.events, &CCameraEvents::CaptureChanged, this, &CCameraDeskViewModel::ShowCapture);
    connect(&m_parts.events, &CCameraEvents::SetsCleared, this, [this](const std::filesystem::path& folder) {
        m_setFolder = GetPathText(folder);
        emit Changed();
    });
    connect(&m_parts.sets, &CSetListModel::HeadChanged, this, &CCameraDeskViewModel::Changed);
    connect(&m_parts.notice, &CCameraNoticeViewModel::ActionRequested, this, &CCameraDeskViewModel::FinishNotice);
}

// The jobs below touch no member that changes and only queue copies, which Qt hands over in their order, after what
// CCameraEvents got from the same job, and drops when this object is destroyed first.

void CCameraDeskViewModel::StartUp()
{
    m_parts.settings.StartUp();
    m_workTimer.start();
}

void CCameraDeskViewModel::BeginShutdown()
{
    m_workTimer.stop();
    // A set that the camera thread has decided on already comes first. One that it decides on later finds no camera any more.
    m_linkThread.Post([this](const std::stop_token&) { m_useCases.link.CloseAll(); }, [this] { ShowUnexpectedError(); });
}

void CCameraDeskViewModel::Check(const QString& serial, bool bChecked)
{
    const auto change = [this, sSerialNumber = serial.toStdString(), bChecked] {
        if (bChecked)
        {
            m_useCases.link.Check(sSerialNumber);
        }
        else
        {
            m_useCases.link.Uncheck(sSerialNumber);
        }
    };
    // The link thread finds nothing to do before the camera thread has changed the check.
    PostJob(change, [this] {
        m_bCheckChanged = true;
        Settle();
    });
}

void CCameraDeskViewModel::Select(const QString& serial)
{
    const std::string sSerialNumber = serial.toStdString();
    ++m_iSelecting;
    ShowSelected(sSerialNumber);
    const auto select = [this, sSerialNumber] { m_useCases.roster.Select(sSerialNumber); };
    PostJob(select, [this] {
        --m_iSelecting;
        if (m_iSelecting == 0)
        {
            // Mostly the same camera, but the list may have lost it, or have selected one that was connected after the click.
            ShowSelected(m_toldSelected);
        }
    });
}

void CCameraDeskViewModel::CaptureSet()
{
    m_parts.settings.SendWaiting();
    ++m_iRequesting;
    const auto request = [this] {
        if (m_useCases.setCapture.Request())
        {
            // Not from the thread of the window, which may be past BeginShutdown before it hears of the request.
            m_linkThread.Post([this](const std::stop_token&) { m_useCases.setCapture.Run(std::chrono::steady_clock::now()); }, [this] { ShowUnexpectedError(); });
        }
    };
    PostJob(request, [this] {
        --m_iRequesting;
        HalveFrameRates();
    });
}

CCameraListModel* CCameraDeskViewModel::GetList() const noexcept
{
    return &m_parts.list;
}

CVideoCellModel* CCameraDeskViewModel::GetCells() const noexcept
{
    return &m_parts.cells;
}

CCameraSettingsViewModel* CCameraDeskViewModel::GetSettings() const noexcept
{
    return &m_parts.settings;
}

CSetListModel* CCameraDeskViewModel::GetSets() const noexcept
{
    return &m_parts.sets;
}

CCameraNoticeViewModel* CCameraDeskViewModel::GetNotice() const noexcept
{
    return &m_parts.notice;
}

CFrameRouter* CCameraDeskViewModel::GetFrames() const noexcept
{
    return &m_parts.frames;
}

QString CCameraDeskViewModel::GetSelectedSerial() const
{
    return QString::fromStdString(m_selected.value_or(""));
}

QString CCameraDeskViewModel::GetConnectedText() const
{
    return u"%1대"_s.arg(m_connectedCount);
}

QVariantList CCameraDeskViewModel::GetPortLoads() const
{
    return m_portLoads;
}

bool CCameraDeskViewModel::CanFind() const noexcept
{
    return GetActions().bFind;
}

bool CCameraDeskViewModel::CanCaptureSet() const noexcept
{
    return GetActions().bCaptureSet;
}

QString CCameraDeskViewModel::GetCaptureText() const
{
    return m_connectedCount == 0 ? u"동시 촬영"_s : u"동시 촬영 (%1대)"_s.arg(m_connectedCount);
}

QString CCameraDeskViewModel::GetStatusText() const
{
    if (m_capturingSetNumber)
    {
        // As wide as the numbers in the list of the sets.
        return u"묶음 %1 찍는 중"_s.arg(*m_capturingSetNumber, 3, 10, u'0');
    }

    if (m_parts.cameras.IsSearching())
    {
        return u"카메라를 찾는 중"_s;
    }

    return m_setFolder.isEmpty() ? GetCamerasText() : u"%1 · 이미지 저장: %2"_s.arg(GetCamerasText(), m_setFolder);
}

QString CCameraDeskViewModel::GetSetCountText() const
{
    return u"묶음 %1개"_s.arg(m_parts.sets.rowCount());
}

CameraActions CCameraDeskViewModel::GetActions() const noexcept
{
    return GetCameraActions({.bSearching = m_parts.cameras.IsSearching(), .bCapturingSet = m_capturingSetNumber.has_value(), .connectedCount = m_connectedCount, .connectingCount = m_connectingCount});
}

QString CCameraDeskViewModel::GetCamerasText() const
{
    if (m_cameraCount == 0)
    {
        return u"카메라를 찾지 못함"_s;
    }

    return m_connectedCount == 0 ? u"카메라 %1대를 찾음 · 연결한 카메라 없음"_s.arg(m_cameraCount) : u"카메라 %1대의 영상을 보는 중"_s.arg(m_connectedCount);
}

void CCameraDeskViewModel::QueueOnScreen(std::function<void()> show)
{
    QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
}

void CCameraDeskViewModel::PostJob(const std::function<void()>& work, const std::function<void()>& onEnded)
{
    const CJobThread::Job job = [this, work, onEnded](const std::stop_token&) {
        work();
        QueueOnScreen(onEnded);
    };
    m_cameraThread.Post(job, [this, onEnded] {
        ShowUnexpectedError();
        QueueOnScreen(onEnded);
    });
}

void CCameraDeskViewModel::ShowUnexpectedError()
{
    m_useCases.notices.ShowLogged(UnexpectedError{.logFile = m_logFile});
}

void CCameraDeskViewModel::ShowSearch()
{
    m_parts.list.SetSearching(m_parts.cameras.IsSearching());
    emit Changed();
}

void CCameraDeskViewModel::ShowRows(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber)
{
    m_cameraCount = rows.size();
    m_connectedCount = CountChecked(rows, CameraStatus::Connected);
    // A camera that lost its check while it is being connected stays `Connecting` until that has ended, but belongs to no set.
    m_connectingCount = CountChecked(rows, CameraStatus::Connecting);
    m_toldSelected = selectedSerialNumber;
    if (m_iSelecting == 0)
    {
        ShowSelected(m_toldSelected);
    }

    emit Changed();
}

void CCameraDeskViewModel::ShowLoads(const std::vector<PortLoad>& ports)
{
    QVariantList portLoads;
    for (const PortLoad& port : ports)
    {
        portLoads.append(DescribeLoad(port));
    }

    if (portLoads != m_portLoads)
    {
        m_portLoads = std::move(portLoads);
        emit PortLoadsChanged();
    }
}

void CCameraDeskViewModel::ShowSelected(const std::optional<std::string>& serialNumber)
{
    if (serialNumber == m_selected)
    {
        return;
    }

    m_selected = serialNumber;
    m_parts.settings.SetSelected(m_selected);
    emit Changed();
}

void CCameraDeskViewModel::ShowCapture(const std::optional<size_t>& capturingSetNumber)
{
    m_capturingSetNumber = capturingSetNumber;
    HalveFrameRates();
    emit Changed();
}

void CCameraDeskViewModel::HalveFrameRates()
{
    if (m_capturingSetNumber || m_iRequesting > 0)
    {
        return;
    }

    for (const std::string& sSerialNumber : std::exchange(m_toHalve, {}))
    {
        PostJob([this, sSerialNumber] { m_useCases.tuning.HalveFrameRate(sSerialNumber, std::chrono::steady_clock::now()); }, [] {});
    }
}

void CCameraDeskViewModel::FinishNotice(const CameraNotice& notice)
{
    // Not in a job, because one that runs now may show another notice, which nobody would have read then.
    m_useCases.notices.Dismiss();
    if (std::holds_alternative<CameraNotFound>(notice))
    {
        m_parts.cameras.Find();
    }
    else if (const auto* const pNotReceived = std::get_if<ImagesNotReceived>(&notice))
    {
        m_toHalve.push_back(pNotReceived->camera.sSerialNumber);
        HalveFrameRates();
    }
}

void CCameraDeskViewModel::Watch()
{
    if (m_bWatching)
    {
        return;
    }

    m_bWatching = true;
    PostJob([this] { m_useCases.watch.Tick(std::chrono::steady_clock::now()); }, [this] { m_bWatching = false; });
}

void CCameraDeskViewModel::Settle()
{
    if (m_bSettling)
    {
        return;
    }

    m_bSettling = true;
    m_bCheckChanged = false;
    const CJobThread::Job job = [this](const std::stop_token& stopToken) {
        const bool bMore = m_useCases.link.SettleNext(std::chrono::steady_clock::now(), stopToken);
        QueueOnScreen([this, bMore] { FinishSettling(bMore); });
    };
    m_linkThread.Post(job, [this] {
        ShowUnexpectedError();
        QueueOnScreen([this] { FinishSettling(false); });
    });
}

void CCameraDeskViewModel::FinishSettling(bool bMore)
{
    m_bSettling = false;
    if (bMore || m_bCheckChanged)
    {
        Settle();
    }
}
