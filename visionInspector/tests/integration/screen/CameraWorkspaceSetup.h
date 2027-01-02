#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <opencv2/core.hpp>

#include "CameraDeskViewModel.h"
#include "CameraEvents.h"
#include "CameraLink.h"
#include "CameraListModel.h"
#include "CameraNoticeBoard.h"
#include "CameraNoticeViewModel.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSettingsViewModel.h"
#include "CameraStatus.h"
#include "CameraTuning.h"
#include "CameraWatch.h"
#include "FakeCameraNetwork.h"
#include "FakeCaptureStore.h"
#include "FakePresetRepository.h"
#include "FakeSetRecordWriter.h"
#include "FrameRouter.h"
#include "ICameraNetwork.h"
#include "IClock.h"
#include "JobThread.h"
#include "PresetShelf.h"
#include "SetCapture.h"
#include "SetListModel.h"
#include "SharedCameraGateway.h"
#include "VideoCellModel.h"

class CCameraViewModel;
class CFakeImageReader;
class ICameraGateway;
class ILogger;
enum class SetKind;
struct CameraDescriptor;
struct FoundCamera;
struct SyncSet;

/**
 * @brief Let the window and the jobs behind it go on until something is true, or fail the QML test that runs.
 * @param isTrue Tells whether it is true now.
 * @param pszGoal What should become true, for the report of the test.
 */
void WaitOnScreen(const std::function<bool()>& isTrue, const char* pszGoal);

/**
 * @brief A state of the camera workspace in `docs/camera/mockup.html`.
 */
enum class MockupState
{
    None,      ///< `camera-none`: no camera was found
    Found,     ///< `camera-found`: no camera is connected yet
    Grid,      ///< `camera-grid`: four cameras are connected
    Single,    ///< `camera-single`: the same with other values of the camera that is to be enlarged
    Sync,      ///< `camera-sync`: four cameras are connected and captured three sets, and the images of the last one are shown
    Lost,      ///< `camera-lost`: one of the four is lost
    Dropped,   ///< `camera-dropped`: images of one of the four do not arrive
    Inspecting ///< `camera-inspecting`: the inspection workspace uses one of the four
};

/**
 * @brief Look up a state by the name that the mockup gives it.
 * @param name Name such as `camera-grid`.
 * @return The state, or nothing when it is no state of the camera workspace.
 */
[[nodiscard]] std::optional<MockupState> FindMockupState(const QString& name);

// The cameras are those of `CFakeCameraNetwork`. The four that stand for the ones of the mockup share port 1: `SERIAL1` (`1MP_1`, grey), `SERIAL3` (`5MP_1`, color),
// `SERIAL5` (`5MP_10`, grey) and `SERIAL6` (`12MP_1`, color). Another program uses `SERIAL9`. Every model has two presets, except for that of `SERIAL3` and `SERIAL4`, which has none.
// A set comes from the connected cameras as in the program when a person presses the button for it, a test calls `CaptureSet` or the state is `camera-sync`. `setup.HoldSet` stops it in the middle.
// The sets of `AddSet` and the functions after it only tell the window what a capture tells it, with the same four cameras unless a function says otherwise, also when those are not connected. The
// program does not know of them, so a test that adds one captures no more sets after that. Both kinds look the same: set 3 is from 14:03:26.412 and the others are 7 s apart, which is true of
// captured sets only in the first folder and while every capture gives a set. The spread is 0.34 ms, and an image has the shape that its camera gives it and is brighter than that of the camera
// before, at the edges by `SET_BRIGHTNESS_STEP`.

/**
 * @brief The camera workspace of a program over nine cameras in memory, put together as `main.cpp` does, whose connected cameras send images all the time. The QML tests know it as `setup.cameraWorkspace` and name the cameras by their serial numbers, and each function that they can call returns when the window can show what came of it.
 */
class CCameraWorkspaceSetup final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(CSetListModel* sets READ GetSets CONSTANT)

public:
    static constexpr int SET_BRIGHTNESS_STEP = 12; ///< How much brighter than `SERIAL1` the image of `SERIAL2` in a set is, and so on, in gray levels

    /**
     * @param clock Tells when a preset is saved; must outlive this object.
     * @param logger Gets the log; must outlive this object.
     * @param imageFiles What `image://inspection/…` shows, which gets the images of the sets; must outlive this object.
     * @param logFile Full path of the log file that the notices name.
     */
    CCameraWorkspaceSetup(const IClock& clock, ILogger& logger, CFakeImageReader& imageFiles, const std::filesystem::path& logFile);

    /**
     * @brief Get the cameras, to set where the program has to wait for them.
     * @return Network of the nine cameras.
     */
    [[nodiscard]] CFakeCameraNetwork& GetNetwork() noexcept;

    /**
     * @brief Get where the sets are saved, to set where a capture has to wait.
     * @return Disk that only the sets use.
     */
    [[nodiscard]] CFakeCaptureStore& GetCaptureStore() noexcept;

    /**
     * @brief Get what the inspection workspace of the same program finds its cameras with.
     * @return Gateway that shares the cameras with this workspace.
     */
    [[nodiscard]] ICameraGateway& GetGateway() noexcept;

    /**
     * @brief Get what `Main.qml` knows as `cameraDesk`.
     * @return The view model, or `nullptr` before `StartUp` and after `FinishShutdown`.
     */
    [[nodiscard]] CCameraDeskViewModel* GetDesk() noexcept;

    /**
     * @brief Get the list of the sets.
     * @return The one list of this workspace.
     */
    [[nodiscard]] CSetListModel* GetSets() noexcept;

    /**
     * @brief Give the cameras the values that they have in a state of the mockup, before a program searches for them.
     * @param state State that is wanted.
     */
    void PrepareState(MockupState state);

    /**
     * @brief Make the view model of the workspace and begin its regular work.
     * @param cameras Searches for the cameras; must live until `FinishShutdown`.
     */
    void StartUp(CCameraViewModel& cameras);

    /**
     * @brief Connect to the cameras of a state of the mockup and let happen what it shows, after the first search has ended.
     * @param state The same as for `PrepareState`.
     */
    void EnterState(MockupState state);

    /** @brief Wait until the window shows the right number of images per second in each cell, and the brightness of the selected camera. */
    void WaitForImages();

    /** @brief End the regular work, let every camera be disconnected and stop the threads of this workspace, but wait for none of that, because the threads of the inspection workspace end first. */
    void BeginShutdown();

    /** @brief End the threads of this workspace, after those of the inspection workspace, and then its view model. */
    void FinishShutdown();

    /**
     * @brief Check cameras one right after the other, as a person does, and wait for their images.
     * @param serials Serial numbers of cameras that are `Found`, the last of which is selected then.
     */
    Q_INVOKABLE void Connect(const QStringList& serials);

    /**
     * @brief Let a connected camera send no images and answer nothing any more, and let the program find that out now instead of after `CCameraWatch::LOST_AFTER`.
     * @param serial Serial number of the camera, which stays `Lost` until its check is removed.
     */
    Q_INVOKABLE void PullCable(const QString& serial);

    /**
     * @brief Let a connected camera send nothing but images of one grey from now on, the first one right away.
     * @param serial Serial number of the camera.
     * @param iLevel Brightness of every pixel from 0 to 255; at 255 the whole image is as bright as it can be.
     */
    Q_INVOKABLE void SendGrey(const QString& serial, int iLevel);

    /**
     * @brief Change the frame rate of a connected camera as a person does, and wait some seconds until the window shows that so many images arrive.
     * @param serial Serial number of the camera.
     * @param iFramesPerSecond Images per second that the camera sends from now on; 5 for `SERIAL6` fill the port of `camera-grid` to 88 %.
     */
    Q_INVOKABLE void SetFrameRate(const QString& serial, int iFramesPerSecond);

    /**
     * @brief Let the computer miss images of a connected camera.
     * @param serial Serial number of the camera.
     * @param iCount Number of missed images since the camera was connected; the window shows less after a person has halved the frame rate, which counts from zero again.
     */
    Q_INVOKABLE void SetLostCount(const QString& serial, int iCount);

    /**
     * @brief Let another program use a camera or let go of it, and search again.
     * @param serial Serial number of a camera that is not checked.
     * @param bInUse Whether the other program uses it.
     */
    Q_INVOKABLE void SetInUse(const QString& serial, bool bInUse);

    /**
     * @brief Choose whether a color camera ever ends to adjust its white balance on its own, which it does with red 30 and blue 90.
     * @param serial Serial number of the camera.
     * @param bEnds Whether it does, as at first; if not, it goes on until this function lets it end soon after or a person stops it.
     */
    Q_INVOKABLE void SetBalanceEnds(const QString& serial, bool bEnds);

    /**
     * @brief Choose whether presets can be saved from now on.
     * @param bSavable Whether they can, as at first.
     */
    Q_INVOKABLE void SetPresetsSavable(bool bSavable);

    /**
     * @brief Look at the values that a camera has, connected or not.
     * @param serial Serial number of the camera.
     * @return `exposure` in ms, `gain` in dB, `frameRate`, `red` and `blue`, the last two also for a camera without color.
     */
    Q_INVOKABLE [[nodiscard]] QVariantMap GetValues(const QString& serial);

    /**
     * @brief Press the button for a set as a person does, and wait until the capture is over, whatever came of it.
     */
    Q_INVOKABLE void CaptureSet();

    /**
     * @brief Choose whether the image of a camera arrives in the sets from now on.
     * @param serial Serial number of the camera.
     * @param bArrives Whether it does, as at first; if not, the camera still sends its video, and nobody really waits for the image.
     */
    Q_INVOKABLE void SetImageArrives(const QString& serial, bool bArrives);

    /**
     * @brief Add the next set to the list and let its capture end.
     * @param kind `good`, or the same with a third camera that is different: `missing` without one, `unmeasured` as it followed no clock, `late` with a spread of 1.20 ms, or `broken` with an image that cannot be read; or `split` with the last two cameras on another clock.
     */
    Q_INVOKABLE void AddSet(const QString& kind);

    /**
     * @brief Add the next set as `AddSet` does, which is a good one of another number of cameras.
     * @param iCameraCount Number of cameras from 1 to 9, which are the first ones of the list; the spread of a single one cannot be measured.
     */
    Q_INVOKABLE void AddSetOf(int iCameraCount);

    /**
     * @brief Add good sets one after the other as `AddSet` does.
     * @param iCount Number of sets to add.
     */
    Q_INVOKABLE void AddSets(int iCount);

    /**
     * @brief Let a capture begin a new folder and give no set, so that the list is empty and the next set is the first one again.
     */
    Q_INVOKABLE void ClearSets();

private:
    /** @brief The images that a camera sends. */
    struct Stream
    {
        cv::Mat image;                                ///< Image that it sends again and again
        std::chrono::steady_clock::time_point nextAt; ///< Time at which the next one arrives
        bool bPlugged = true;                         ///< It can send images
    };

    /** @brief Take over another list of cameras. */
    void ShowRows(const std::vector<CameraRow>& rows);

    /** @brief Find the images that a camera sends, or fail the QML test that runs and give `nullptr` when it has not sent any. */
    [[nodiscard]] Stream* FindStream(const QString& serial);

    /** @brief Let every connected camera send its images up to a time. */
    void SendImages(std::chrono::steady_clock::time_point until);

    /** @brief Let a camera send its next image, whether it is due or not, or tell that it does not send its video now. */
    bool SendNext(const std::string& sSerialNumber, Stream& stream);

    /** @brief Check cameras and wait until they are connected, but not for their images. */
    void Check(const QStringList& serials);

    /** @brief Change the frame rate of a camera as a person does, and wait until the camera has it. */
    void ChangeFrameRate(const QString& serial, int iFramesPerSecond);

    /** @brief Tell whether `WaitForImages` has nothing to wait for. */
    [[nodiscard]] bool AreImagesShown();

    /** @brief Tell whether a camera is in the list with a status. */
    [[nodiscard]] bool HasStatus(const QString& serial, CameraStatus status) const;

    /** @brief Read how many images per second a camera sends. */
    [[nodiscard]] double GetFrameRate(const std::string& sSerialNumber);

    /** @brief Let the window hear of a capture that saves the next set, from its request to its end. */
    void FinishCapture(const std::vector<FoundCamera>& cameras, SetKind kind);

    /** @brief Let the window read the images of a new set. */
    void KeepSetImages(const SyncSet& set);

    /** @brief Get what a camera captures in every set, which is drawn only once. */
    [[nodiscard]] const cv::Mat& GetSetImage(const CameraDescriptor& camera);

    CFakeImageReader& m_imageFiles;
    const std::filesystem::path m_logFile;

    // Each member uses only those above it, which therefore live longer.
    CFakeCameraNetwork m_network;
    CFakePresetRepository m_presetRepository;
    const std::unique_ptr<ICameraNetwork> m_pSetNetwork; ///< `m_network` for the sets
    const std::unique_ptr<const IClock> m_pSetClock;     ///< Only for the sets
    std::vector<std::string> m_storeCalls;               ///< Nobody reads it, but the disk needs it
    CFakeCaptureStore m_captureStore{m_storeCalls};
    CFakeSetRecordWriter m_setRecords;
    CCameraEvents m_events;
    CFrameRouter m_frames;
    CCameraRoster m_roster{m_events};
    CCameraNoticeBoard m_notices;
    CPresetShelf m_presets{m_presetRepository};
    CCameraLink m_link;
    CCameraTuning m_tuning;
    CCameraWatch m_watch{m_roster, m_notices, m_events};
    CSetCapture m_setCapture;
    CSharedCameraGateway m_gateway;
    CJobThread m_cameraThread;
    CJobThread m_linkThread;
    CCameraListModel m_list{m_events};
    CVideoCellModel m_cells{m_events, m_frames};
    CCameraSettingsViewModel m_settings;
    CSetListModel m_sets{m_events};
    CCameraNoticeViewModel m_notice{m_events};
    std::optional<CCameraDeskViewModel> m_desk;
    CCameraViewModel* m_pCameras = nullptr; ///< Of the program, or `nullptr` before `StartUp`

    std::vector<CameraRow> m_rows;    ///< List that the window shows
    std::vector<CameraStats> m_stats; ///< What the window knows about the images of the connected cameras
    int m_iLooks = 0;                 ///< How often it was told that
    int m_iEndedCaptures = 0;         ///< How often it was told that the capture of a set is over
    std::map<std::string, Stream> m_streams;
    std::map<std::string, cv::Mat> m_setImages; ///< By the serial numbers of the cameras
    QTimer m_imageTimer;
};
