#pragma once

#include <cstddef>
#include <filesystem>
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
#include "ISetListObserver.h"
#include "SyncSet.h"

/**
 * @brief What happens in the camera workspace, handed from any thread to the thread of this object as signals. Each interface keeps the order of its calls.
 */
class CCameraEvents final : public QObject, public IRosterObserver, public ICameraSettingsObserver, public ICameraWatchObserver, public ISetListObserver, public ICameraNoticeObserver
{
    Q_OBJECT

public:
    void OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) override;
    void OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) override;
    void OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) override;
    void OnBrightness(const std::optional<CameraBrightness>& brightness) override;
    void OnCaptureChanged(const std::optional<size_t>& capturingSetNumber) override;
    void OnSetsCleared(const std::filesystem::path& folder) override;
    void OnSetAdded(const SyncSet& set) override;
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
     * @brief Tell what `OnCaptureChanged` got.
     * @param capturingSetNumber Number of the requested set in its folder, from 1, or nothing when the capture is over and its cameras can be used again.
     */
    void CaptureChanged(const std::optional<size_t>& capturingSetNumber);

    /**
     * @brief Tell what `OnSetsCleared` got.
     * @param folder Full path of the new folder, which holds one folder for each camera.
     */
    void SetsCleared(const std::filesystem::path& folder);

    /**
     * @brief Tell what `OnSetAdded` got.
     * @param set The new set, of which at least one image was saved.
     */
    void SetAdded(const SyncSet& set);

    /**
     * @brief Tell what `OnNoticeChanged` got.
     * @param notice The notice that a person sees from now on, or nothing when the last one is gone.
     */
    void NoticeChanged(const std::optional<CameraNotice>& notice);

private:
    /** @brief Do something later on the thread of this object, which may be called from any thread. */
    void QueueOnScreen(std::function<void()> tell);
};
