#include "CameraNoticeBoard.h"

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "CameraDescriptor.h"
#include "CameraNotice.h"
#include "ICameraNoticeObserver.h"
#include "ILogger.h"
#include "Notice.h"

/** @brief Tell whether a notice is the one of a type about a camera. */
template <typename NoticeAboutCamera>
static bool IsAbout(const std::optional<CameraNotice>& notice, const std::string& sSerialNumber) noexcept
{
    const auto* const pNotice = notice ? std::get_if<NoticeAboutCamera>(&*notice) : nullptr;
    return pNotice != nullptr && pNotice->camera.sSerialNumber == sSerialNumber;
}

CCameraNoticeBoard::CCameraNoticeBoard(ICameraNoticeObserver& observer, ILogger& logger)
    : m_observer(observer),
      m_logger(logger)
{
}

void CCameraNoticeBoard::Show(const CameraNotice& notice, std::string_view cause)
{
    const std::scoped_lock lock{m_mutex};
    const auto* const pNotReceived = std::get_if<ImagesNotReceived>(&notice);
    if (pNotReceived == nullptr || !m_notice)
    {
        LogCameraNotice(m_logger, notice, cause);
        Replace(notice);
        return;
    }

    // A port with too much to carry drops images of all its cameras many times a second. Their notices would hide an
    // error before a person can read it, and fill the log.
    const std::string& sSerialNumber = pNotReceived->camera.sSerialNumber;
    if (IsAbout<ImagesNotReceived>(m_notice, sSerialNumber))
    {
        Update(notice);
    }
    else if (m_loggedHiddenCameras.insert(sSerialNumber).second)
    {
        LogCameraNotice(m_logger, notice, cause);
    }
}

void CCameraNoticeBoard::ShowLogged(const CameraNotice& notice)
{
    const std::scoped_lock lock{m_mutex};
    Replace(notice);
}

void CCameraNoticeBoard::UpdateImagesNotReceived(const ImagesNotReceived& notice)
{
    const std::scoped_lock lock{m_mutex};
    if (IsAbout<ImagesNotReceived>(m_notice, notice.camera.sSerialNumber))
    {
        Update(notice);
    }
}

void CCameraNoticeBoard::Dismiss()
{
    const std::scoped_lock lock{m_mutex};
    if (m_notice)
    {
        Replace(std::nullopt);
    }
}

void CCameraNoticeBoard::ResolveCameraNotFound()
{
    const std::scoped_lock lock{m_mutex};
    if (m_notice && std::holds_alternative<CameraNotFound>(*m_notice))
    {
        Replace(std::nullopt);
    }
}

void CCameraNoticeBoard::ResolveCameraLost(const std::string& sSerialNumber)
{
    const std::scoped_lock lock{m_mutex};
    if (IsAbout<CameraLost>(m_notice, sSerialNumber))
    {
        Replace(std::nullopt);
    }
}

void CCameraNoticeBoard::ResolveImagesNotReceived(const std::string& sSerialNumber)
{
    const std::scoped_lock lock{m_mutex};
    if (IsAbout<ImagesNotReceived>(m_notice, sSerialNumber))
    {
        Replace(std::nullopt);
    }
}

void CCameraNoticeBoard::Replace(const std::optional<CameraNotice>& notice)
{
    m_loggedHiddenCameras.clear();
    Update(notice);
}

void CCameraNoticeBoard::Update(const std::optional<CameraNotice>& notice)
{
    m_notice = notice;
    // The caller holds the lock, so that the observer gets the changes in their order.
    m_observer.OnNoticeChanged(m_notice);
}
