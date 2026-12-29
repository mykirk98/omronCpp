#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QObject>

#include "Brightness.h"
#include "CameraNotice.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "ICameraNoticeObserver.h"
#include "ICameraSettingsObserver.h"
#include "ICameraWatchObserver.h"
#include "IRosterObserver.h"

/**
 * @brief What happens in the camera workspace, handed from any thread to the thread of this object as signals. Each interface keeps the order of its calls.
 */
class CCameraEvents final : public QObject, public IRosterObserver, public ICameraSettingsObserver, public ICameraWatchObserver, public ICameraNoticeObserver
{
    Q_OBJECT

public:
    void OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) override;
    void OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) override;
    void OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) override;
    void OnBrightness(const std::optional<CameraBrightness>& brightness) override;
    void OnNoticeChanged(const std::optional<CameraNotice>& notice) override;

signals:
    /**
     * @brief Tell what `OnRosterChanged` got.
     * @param rows Every line of the list, in the order of the names.
     * @param selectedSerialNumber Serial number of the selected camera, or nothing when none is selected.
     */
    void RosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber);

    /**
     * @brief Tell what `OnSettingsChanged` got.
     * @param sSerialNumber Serial number of the camera.
     * @param settings Values that the camera uses.
     * @param bBalancing Whether the camera is adjusting its white balance.
     */
    void SettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing);

    /**
     * @brief Tell what `OnStats` got.
     * @param cameras Every connected camera.
     * @param ports Every port with a connected camera.
     */
    void StatsChanged(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports);

    /**
     * @brief Tell what `OnBrightness` got.
     * @param brightness Brightness of the newest image of the selected camera, with that camera, or nothing when there is none to show.
     */
    void BrightnessChanged(const std::optional<CameraBrightness>& brightness);

    /**
     * @brief Tell what `OnNoticeChanged` got.
     * @param notice The notice that a person sees from now on, or nothing when the last one is gone.
     */
    void NoticeChanged(const std::optional<CameraNotice>& notice);

private:
    /** @brief Do something later on the thread of this object, which may be called from any thread. */
    void QueueOnScreen(std::function<void()> tell);
};
