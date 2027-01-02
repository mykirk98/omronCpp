#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include "CameraActions.h"
#include "CameraListModel.h"
#include "CameraNotice.h"
#include "CameraNoticeViewModel.h"
#include "CameraRow.h"
#include "CameraSettingsViewModel.h"
#include "FrameRouter.h"
#include "SetListModel.h"
#include "VideoCellModel.h"

class CCameraEvents;
class CCameraLink;
class CCameraNoticeBoard;
class CCameraRoster;
class CCameraTuning;
class CCameraViewModel;
class CCameraWatch;
class CJobThread;
class CSetCapture;

/**
 * @brief What `CCameraDeskViewModel` does with the cameras, almost always in a job. Others may use these objects at the same time.
 */
struct CameraDeskUseCases
{
    CCameraLink& link;           ///< Changes the checks on the camera thread, and connects and disconnects on the link thread
    CCameraRoster& roster;       ///< Gets the camera that a person selects, on the camera thread
    CCameraWatch& watch;         ///< Looks at the images that arrive, on the camera thread
    CCameraTuning& tuning;       ///< Halves the frame rate of a camera, on the camera thread
    CSetCapture& setCapture;     ///< Decides on a set on the camera thread, and captures it on the link thread
    CCameraNoticeBoard& notices; ///< Gets the unexpected errors on the threads of the jobs, and a pressed button on the thread of the window
};

/**
 * @brief The other parts of the camera workspace on the screen, which live on the thread of `CCameraDeskViewModel`.
 */
struct CameraDeskParts
{
    const CCameraEvents& events;        ///< Tells how the cameras and the ports are doing
    CCameraViewModel& cameras;          ///< Searches for the cameras, for the first time only after the workspace was made
    CCameraListModel& list;             ///< List of the cameras
    CVideoCellModel& cells;             ///< Cells of the videos
    CCameraSettingsViewModel& settings; ///< Settings of the selected camera
    CSetListModel& sets;                ///< List of the sets
    CCameraNoticeViewModel& notice;     ///< Notice at the top
    CFrameRouter& frames;               ///< Images that the cells draw
};

/**
 * @brief The camera workspace as QML gets it, with its parts, its tool bar and its status line. It also lets the camera thread and the link thread do their regular work.
 */
class CCameraDeskViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(CameraDeskViewModel)
    QML_UNCREATABLE("CameraDeskViewModel is made in C++")
    Q_PROPERTY(CCameraListModel* list READ GetList CONSTANT)
    Q_PROPERTY(CVideoCellModel* cells READ GetCells CONSTANT)
    Q_PROPERTY(CCameraSettingsViewModel* settings READ GetSettings CONSTANT)
    Q_PROPERTY(CSetListModel* sets READ GetSets CONSTANT)
    Q_PROPERTY(CCameraNoticeViewModel* notice READ GetNotice CONSTANT)
    Q_PROPERTY(CFrameRouter* frames READ GetFrames CONSTANT)
    Q_PROPERTY(QString selectedSerial READ GetSelectedSerial NOTIFY Changed)
    Q_PROPERTY(QString connectedText READ GetConnectedText NOTIFY Changed)
    Q_PROPERTY(QVariantList portLoads READ GetPortLoads NOTIFY PortLoadsChanged)
    Q_PROPERTY(bool canFind READ CanFind NOTIFY Changed)
    Q_PROPERTY(bool canCaptureSet READ CanCaptureSet NOTIFY Changed)
    Q_PROPERTY(QString captureText READ GetCaptureText NOTIFY Changed)
    Q_PROPERTY(QString statusText READ GetStatusText NOTIFY Changed)
    Q_PROPERTY(QString setCountText READ GetSetCountText NOTIFY Changed)

public:
    static constexpr std::chrono::milliseconds WORK_INTERVAL{250}; ///< Time from one look at the cameras, and at what is to connect or disconnect, to the next

    /**
     * @param cameraThread Runs the short jobs; must outlive this object, and end its jobs before this object is destroyed.
     * @param linkThread Runs the jobs that connect, disconnect and capture sets, one at a time; must live and end its jobs like `cameraThread`, and outlive the jobs of that, which post some of them.
     * @param useCases What the jobs do; must outlive those jobs and this object.
     * @param parts Rest of the workspace; must outlive this object.
     * @param logFile Full path of the log file, which the notice names after an unexpected error.
     */
    CCameraDeskViewModel(CJobThread& cameraThread, CJobThread& linkThread, const CameraDeskUseCases& useCases, const CameraDeskParts& parts, std::filesystem::path logFile);

    /**
     * @brief Load the presets and begin the regular work, once when the program starts.
     */
    void StartUp();

    /**
     * @brief End the regular work and let the link thread disconnect every camera as its last job, once after the window was closed and before that thread gets its stop.
     */
    void BeginShutdown();

    /**
     * @brief Check a camera to connect to it, or remove its check to disconnect it, which the list shows once the camera thread did it.
     * @param serial Serial number of the camera.
     * @param bChecked Whether the camera is to be checked; what the state of the camera does not allow changes nothing.
     */
    Q_INVOKABLE void Check(const QString& serial, bool bChecked);

    /**
     * @brief Select another camera, which every part of the workspace shows at once.
     * @param serial Serial number of a camera in the list.
     */
    Q_INVOKABLE void Select(const QString& serial);

    /**
     * @brief Capture a set with the connected cameras after they got the last values of the sliders, or do nothing when no set can be captured any more by then.
     */
    Q_INVOKABLE void CaptureSet();

    /**
     * @brief Get the list of the cameras.
     * @return The one list of this workspace, never `nullptr`, as all parts below.
     */
    [[nodiscard]] CCameraListModel* GetList() const noexcept;

    /**
     * @brief Get the cells of the videos.
     * @return The one model of the cells.
     */
    [[nodiscard]] CVideoCellModel* GetCells() const noexcept;

    /**
     * @brief Get the settings of the selected camera.
     * @return The one object for the settings of all cameras.
     */
    [[nodiscard]] CCameraSettingsViewModel* GetSettings() const noexcept;

    /**
     * @brief Get the list of the sets.
     * @return The one list of this workspace.
     */
    [[nodiscard]] CSetListModel* GetSets() const noexcept;

    /**
     * @brief Get the notice of this workspace.
     * @return The one object for all notices.
     */
    [[nodiscard]] CCameraNoticeViewModel* GetNotice() const noexcept;

    /**
     * @brief Get where the videos get their images.
     * @return Router of the images of all cameras.
     */
    [[nodiscard]] CFrameRouter* GetFrames() const noexcept;

    /**
     * @brief Get the camera that a person clicked last, or that the program selected after it had taken over that click.
     * @return Serial number of the camera, or an empty text when none is selected.
     */
    [[nodiscard]] QString GetSelectedSerial() const;

    /**
     * @brief Get how many cameras are `Connected`, not counting those that are `Lost` or `Inspecting`.
     * @return Number with its unit, such as `4대`.
     */
    [[nodiscard]] QString GetConnectedText() const;

    /**
     * @brief Get how much each port carries that has a `Connected` camera, in the order of the numbers of the ports.
     * @return Maps with a `text` such as `포트 1 · 373 / 1000 Mbps`, or `포트 1 · 373 Mbps` when `limited` is `false` because the speed of the link is not known, the `share` of that speed from 0 to 1, and `high` when the port is almost full.
     */
    [[nodiscard]] QVariantList GetPortLoads() const;

    /**
     * @brief Tell whether a person can search for the cameras.
     */
    [[nodiscard]] bool CanFind() const noexcept;

    /**
     * @brief Tell whether a person can capture a set.
     */
    [[nodiscard]] bool CanCaptureSet() const noexcept;

    /**
     * @brief Get what the button for a set says.
     * @return Text with the number of `Connected` cameras, such as `동시 촬영 (4대)`, or without one when there is none.
     */
    [[nodiscard]] QString GetCaptureText() const;

    /**
     * @brief Get what the status line tells.
     * @return Text about the set that is being captured, else about the search, else about how many cameras there are, followed by the full path of the folder of the sets once there is one.
     */
    [[nodiscard]] QString GetStatusText() const;

    /**
     * @brief Get how many sets the list has.
     * @return Number with its unit, such as `묶음 3개`.
     */
    [[nodiscard]] QString GetSetCountText() const;

signals:
    /**
     * @brief Tell that anything but the ports may be different.
     */
    void Changed();

    /**
     * @brief Tell that the ports carry more or less than before.
     */
    void PortLoadsChanged();

private:
    /** @brief Decide which buttons can be pressed, without those that depend on the selected camera, which `CCameraSettingsViewModel` decides on. */
    [[nodiscard]] CameraActions GetActions() const noexcept;

    /** @brief Write how many cameras there are and how many of them send their images to this workspace. */
    [[nodiscard]] QString GetCamerasText() const;

    /** @brief Do something later on the thread of this object, which may be called from any thread. */
    void QueueOnScreen(std::function<void()> show);

    /** @brief Do something on the camera thread, and then something on this thread, also after an unexpected error, which a person is told about. */
    void PostJob(const std::function<void()>& work, const std::function<void()>& onEnded);

    /** @brief Tell a person about an unexpected error that is in the log already, which may be called from any thread. */
    void ShowUnexpectedError();

    /** @brief Take over that a search began or ended. */
    void ShowSearch();

    /** @brief Take over another list of cameras. */
    void ShowRows(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber);

    /** @brief Take over how much the ports carry, and tell QML only a difference, because it makes the bars anew each time. */
    void ShowLoads(const std::vector<PortLoad>& ports);

    /** @brief Show a camera as the selected one in every part of the workspace. */
    void ShowSelected(const std::optional<std::string>& serialNumber);

    /** @brief Take over that a set is being captured, or that the capture is over. */
    void ShowCapture(const std::optional<size_t>& capturingSetNumber);

    /** @brief Halve the frame rates that a person wants halved, unless a set is being captured or about to be, when no camera takes a value. */
    void HalveFrameRates();

    /** @brief Remove a notice whose button was pressed, and do what that button promises. */
    void FinishNotice(const CameraNotice& notice);

    /** @brief Let the camera thread look at the images, unless it has yet to end the last look. */
    void Watch();

    /** @brief Let the link thread do the next thing that takes long, unless it has yet to end the last one. */
    void Settle();

    /** @brief Take over that the link thread ended a job of `Settle`, and post the next one if there may be more to do. */
    void FinishSettling(bool bMore);

    CJobThread& m_cameraThread;
    CJobThread& m_linkThread;
    const CameraDeskUseCases m_useCases; ///< Only for the jobs, except that a pressed button removes its notice at once
    const CameraDeskParts m_parts;
    const std::filesystem::path m_logFile;
    QTimer m_workTimer;
    bool m_bWatching = false;     ///< A job of `Watch` waits or runs
    bool m_bSettling = false;     ///< A job of `Settle` waits or runs
    bool m_bCheckChanged = false; ///< A check changed after the last job of `Settle` was posted, which that job may have missed
    size_t m_cameraCount = 0;
    size_t m_connectedCount = 0;
    size_t m_connectingCount = 0;
    QVariantList m_portLoads;
    std::optional<std::string> m_selected;      ///< Serial number of the camera that the screen shows as the selected one
    std::optional<std::string> m_toldSelected;  ///< The same as the list told it last, which can be older than the last click
    int m_iSelecting = 0;                       ///< Clicks that the list may not know yet
    std::optional<size_t> m_capturingSetNumber; ///< Number of the set that is being captured
    int m_iRequesting = 0;                      ///< Sets that a person wants and the camera thread may not have decided on yet
    std::vector<std::string> m_toHalve;         ///< Serial numbers of the cameras whose frame rates wait for the end of a set
    QString m_setFolder;                        ///< Where the sets of the list are saved; empty before the first one
};
