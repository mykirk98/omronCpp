#include "CameraViewModel.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <Qt>

#include "CameraDescriptor.h"
#include "CameraSearch.h"
#include "JobThread.h"
#include "Notice.h"
#include "NoticeViewModel.h"
#include "SettingsKeeper.h"

CCameraViewModel::CCameraViewModel(CJobThread& jobThread, CJobThread& searchThread, const CameraUseCases& useCases, CNoticeViewModel& notice, std::filesystem::path logFile)
    : m_jobThread{jobThread},
      m_searchThread{searchThread},
      m_useCases{useCases},
      m_notice{notice},
      m_logFile{std::move(logFile)}
{
}

void CCameraViewModel::SetLastSerial(const std::optional<std::string>& lastSerialNumber)
{
    if (m_lastSerialNumber)
    {
        return;
    }

    m_lastSerialNumber = lastSerialNumber;
    // A search can end before the start of the program does, which tells the last camera.
    if (!m_cameras.empty())
    {
        SelectLast();
        emit Changed();
    }
}

void CCameraViewModel::SetLiveMode(bool bLive)
{
    m_bLive = bLive;
    if (bLive)
    {
        Find();
    }
}

void CCameraViewModel::SetInspecting(bool bInspecting)
{
    m_bInspecting = bInspecting;
}

// The jobs below touch no member that changes and only queue copies, which Qt hands over in their order and drops when
// this object is destroyed first.

void CCameraViewModel::Find()
{
    if (m_bSearching)
    {
        return;
    }

    m_bSearching = true;
    m_bSearched = true;
    m_cameras.clear();
    m_selectedIndex.reset();
    const CJobThread::Job job = [this, lastSerialNumber = m_lastSerialNumber](const std::stop_token& stopToken) {
        const CameraSearchOutcome outcome = m_useCases.pSearch->Run(lastSerialNumber, stopToken);
        QueueOnScreen([this, outcome] { FinishSearch(outcome); });
    };
    m_searchThread.Post(job, [this] { QueueOnScreen([this] { FailSearch(); }); });
    emit Changed();
}

void CCameraViewModel::FindOnce()
{
    if (!m_bSearched)
    {
        Find();
    }
}

void CCameraViewModel::Select(int iIndex)
{
    if (iIndex < 0 || static_cast<size_t>(iIndex) >= m_cameras.size())
    {
        return;
    }

    m_selectedIndex = static_cast<size_t>(iIndex);
    m_lastSerialNumber = m_cameras[*m_selectedIndex].sSerialNumber;
    const CJobThread::Job job = [this, sSerialNumber = *m_lastSerialNumber](const std::stop_token&) { m_useCases.settings.SetCameraSerial(sSerialNumber); };
    m_jobThread.Post(job, [this] { QueueOnScreen([this] { ShowUnexpectedError(); }); });
    emit Changed();
}

std::optional<CameraDescriptor> CCameraViewModel::GetSelected() const
{
    return m_selectedIndex ? std::optional{m_cameras[*m_selectedIndex]} : std::nullopt;
}

bool CCameraViewModel::IsSearching() const noexcept
{
    return m_bSearching;
}

QStringList CCameraViewModel::GetNames() const
{
    QStringList names;
    for (const CameraDescriptor& camera : m_cameras)
    {
        names.append(QString::fromStdString(GetCameraName(camera)));
    }

    return names;
}

int CCameraViewModel::GetSelectedIndex() const noexcept
{
    return m_selectedIndex ? static_cast<int>(*m_selectedIndex) : -1;
}

void CCameraViewModel::QueueOnScreen(std::function<void()> show)
{
    QMetaObject::invokeMethod(this, std::move(show), Qt::QueuedConnection);
}

void CCameraViewModel::FinishSearch(const CameraSearchOutcome& outcome)
{
    m_bSearching = false;
    m_cameras = outcome.cameras;
    m_selectedIndex = outcome.selectedIndex;
    // The search may have begun before anybody knew the last camera.
    SelectLast();
    emit Changed();

    if (!outcome.notice)
    {
        m_notice.ClearCameraNotFound();
    }
    else if (IsResultAwaited())
    {
        m_notice.Show(*outcome.notice);
    }
}

void CCameraViewModel::FailSearch()
{
    m_bSearching = false;
    emit Changed();
    emit SearchFailed();

    if (IsResultAwaited())
    {
        ShowUnexpectedError();
    }
}

bool CCameraViewModel::IsResultAwaited() const noexcept
{
    // In the dataset mode and during an inspection, an error would sound as if the work there had stopped.
    return m_bLive && !m_bInspecting;
}

void CCameraViewModel::SelectLast()
{
    const auto last = std::ranges::find_if(m_cameras, [this](const CameraDescriptor& camera) { return camera.sSerialNumber == m_lastSerialNumber; });
    if (last != m_cameras.end())
    {
        m_selectedIndex = static_cast<size_t>(last - m_cameras.begin());
    }
}

void CCameraViewModel::ShowUnexpectedError()
{
    m_notice.Show(UnexpectedError{.logFile = m_logFile});
}
