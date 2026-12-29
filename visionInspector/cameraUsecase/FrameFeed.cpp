#include "FrameFeed.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "CameraFrame.h"

void CFrameFeed::Accept(const CameraFrame& frame)
{
    // Carries the previous image out of the lock, so that nobody waits while its memory is freed.
    cv::Mat image = frame.image;
    const std::scoped_lock lock{m_mutex};
    std::swap(m_latest.image, image);
    ++m_latest.number;
    m_arrivals.push_back(frame.receivedAt);
    // A camera may send images all day, so the times must not pile up.
    while (m_arrivals.front() <= frame.receivedAt - COUNTED_TIME)
    {
        m_arrivals.pop_front();
    }
}

CFrameFeed::Latest CFrameFeed::GetLatest() const
{
    const std::scoped_lock lock{m_mutex};
    return m_latest;
}

size_t CFrameFeed::CountSince(std::chrono::steady_clock::time_point since) const
{
    const std::scoped_lock lock{m_mutex};
    const auto firstAfter = std::ranges::upper_bound(m_arrivals, since);
    return static_cast<size_t>(std::distance(firstAfter, m_arrivals.end()));
}

std::optional<std::chrono::steady_clock::time_point> CFrameFeed::GetLastArrival() const
{
    const std::scoped_lock lock{m_mutex};
    if (m_arrivals.empty())
    {
        return std::nullopt;
    }

    return m_arrivals.back();
}
