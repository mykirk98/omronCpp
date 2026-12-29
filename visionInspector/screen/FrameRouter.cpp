#include "FrameRouter.h"

#include <map>
#include <mutex>
#include <string>
#include <utility>

#include <QMetaObject>
#include <QString>
#include <Qt>
#include <opencv2/core.hpp>

void CFrameRouter::OnFrame(const std::string& sSerialNumber, const cv::Mat& image)
{
    // Becomes the image before it, whose pixels are then freed after the lock.
    cv::Mat replaced = image;
    {
        const std::scoped_lock lock{m_mutex};
        Frame& frame = m_frames[sSerialNumber];
        cv::swap(frame.image, replaced);
        // One event is enough, because it takes the newest image. A window that is busy would collect them otherwise.
        if (std::exchange(frame.bWaiting, true))
        {
            return;
        }
    }

    QMetaObject::invokeMethod(this, [this, sSerialNumber] { Announce(sSerialNumber); }, Qt::QueuedConnection);
}

cv::Mat CFrameRouter::GetLatest(const std::string& sSerialNumber) const
{
    const std::scoped_lock lock{m_mutex};
    const auto found = m_frames.find(sSerialNumber);
    return found == m_frames.end() ? cv::Mat{} : found->second.image;
}

void CFrameRouter::Forget(const std::string& sSerialNumber)
{
    // Outlives the lock, so the pixels are freed after it.
    std::map<std::string, Frame>::node_type forgotten;
    const std::scoped_lock lock{m_mutex};
    forgotten = m_frames.extract(sSerialNumber);
}

void CFrameRouter::Announce(const std::string& sSerialNumber)
{
    {
        const std::scoped_lock lock{m_mutex};
        const auto found = m_frames.find(sSerialNumber);
        // After `Forget`, an event of the forgotten image is still on its way, and perhaps one of a new image as well.
        if (found == m_frames.end() || !std::exchange(found->second.bWaiting, false))
        {
            return;
        }
    }

    emit FrameArrived(QString::fromStdString(sSerialNumber));
}
