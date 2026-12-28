#include "CameraSearch.h"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "ICameraGateway.h"
#include "ILogger.h"
#include "LogEvent.h"
#include "NameOrder.h"
#include "Notice.h"

/** @brief Log why there is no camera to choose, which the notice does not tell. */
static CameraSearchOutcome ReportNotFound(ILogger& logger, const std::string& sCause)
{
    LogNotice(logger, CameraNotFound{}, sCause);
    return {.cameras = {}, .selectedIndex = std::nullopt, .notice = CameraNotFound{}};
}

/** @brief Tell a search that took too long from one that failed, whatever the cause of the error says. */
static std::string DescribeError(const CameraError& error)
{
    if (error.kind == CameraErrorKind::TimedOut)
    {
        return std::format("the search did not end within {} seconds: {}", CCameraSearch::TIMEOUT.count(), error.sCause);
    }

    return "the search failed: " + error.sCause;
}

/** @brief Keep each camera once, and put the cameras in the order of their names. */
static void Arrange(std::vector<CameraDescriptor>& cameras)
{
    std::ranges::sort(cameras, {}, &CameraDescriptor::sSerialNumber);
    const auto repeated = std::ranges::unique(cameras, {}, &CameraDescriptor::sSerialNumber);
    cameras.erase(repeated.begin(), repeated.end());

    // Stable, so that cameras with the same name stay in the order of their serial numbers.
    std::ranges::stable_sort(cameras, names::Less, GetCameraName);
}

/** @brief Find the position of the camera that was used last, or of the first one when that camera is not there. */
static size_t ChooseIndex(const std::vector<CameraDescriptor>& cameras, const std::optional<std::string>& lastSerialNumber)
{
    const auto last = std::ranges::find_if(cameras, [&lastSerialNumber](const CameraDescriptor& camera) { return camera.sSerialNumber == lastSerialNumber; });
    return last == cameras.end() ? 0 : static_cast<size_t>(last - cameras.begin());
}

CCameraSearch::CCameraSearch(ICameraGateway& gateway, ILogger& logger)
    : m_gateway{gateway},
      m_logger{logger}
{
}

CameraSearchOutcome CCameraSearch::Run(const std::optional<std::string>& lastSerialNumber, std::stop_token stopToken)
{
    if (stopToken.stop_requested())
    {
        return {};
    }

    std::expected<std::vector<CameraDescriptor>, CameraError> found = m_gateway.Find(TIMEOUT, stopToken);
    // Asked again instead of looking for `Stopped`, because the stop may have come after the search last asked.
    if (stopToken.stop_requested())
    {
        return {};
    }

    if (!found)
    {
        return ReportNotFound(m_logger, DescribeError(found.error()));
    }

    if (found->empty())
    {
        return ReportNotFound(m_logger, "no camera on the network");
    }

    Arrange(*found);
    LogEvent(m_logger, LogLevel::Info, "cameras_found", {{.key = "count", .sValue = std::to_string(found->size())}});
    const size_t selectedIndex = ChooseIndex(*found, lastSerialNumber);
    return {.cameras = std::move(*found), .selectedIndex = selectedIndex, .notice = std::nullopt};
}
