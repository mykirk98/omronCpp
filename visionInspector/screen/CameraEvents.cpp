#include "CameraEvents.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QMetaObject>
#include <Qt>

#include "Brightness.h"
#include "CameraNotice.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "SyncSet.h"

void CCameraEvents::OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber)
{
    QueueOnScreen([this, rows, selectedSerialNumber] { emit RosterChanged(rows, selectedSerialNumber); });
}

void CCameraEvents::OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing)
{
    QueueOnScreen([this, sSerialNumber, settings, bBalancing] { emit SettingsChanged(sSerialNumber, settings, bBalancing); });
}

void CCameraEvents::OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports)
{
    QueueOnScreen([this, cameras, ports] { emit StatsChanged(cameras, ports); });
}

void CCameraEvents::OnBrightness(const std::optional<CameraBrightness>& brightness)
{
    QueueOnScreen([this, brightness] { emit BrightnessChanged(brightness); });
}

void CCameraEvents::OnCaptureChanged(const std::optional<size_t>& capturingSetNumber)
{
    QueueOnScreen([this, capturingSetNumber] { emit CaptureChanged(capturingSetNumber); });
}

void CCameraEvents::OnSetsCleared(const std::filesystem::path& folder)
{
    QueueOnScreen([this, folder] { emit SetsCleared(folder); });
}

void CCameraEvents::OnSetAdded(const SyncSet& set)
{
    QueueOnScreen([this, set] { emit SetAdded(set); });
}

void CCameraEvents::OnNoticeChanged(const std::optional<CameraNotice>& notice)
{
    QueueOnScreen([this, notice] { emit NoticeChanged(notice); });
}

void CCameraEvents::QueueOnScreen(std::function<void()> tell)
{
    // Queued on the thread of the window as well. A notice that it removes itself would overtake the ones that still wait otherwise.
    QMetaObject::invokeMethod(this, std::move(tell), Qt::QueuedConnection);
}
