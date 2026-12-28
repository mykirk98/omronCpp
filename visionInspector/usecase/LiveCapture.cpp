#include "LiveCapture.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CurrentBasis.h"
#include "ICameraGateway.h"
#include "ICaptureObserver.h"
#include "ICaptureStore.h"
#include "IClock.h"
#include "IConnectedCamera.h"
#include "ILight.h"
#include "ILogger.h"
#include "InspectionItem.h"
#include "InspectionLog.h"
#include "InspectionSession.h"
#include "Judge.h"
#include "LocalTime.h"
#include "LogEvent.h"
#include "Notice.h"
#include "StorageFailure.h"
#include "VerdictBasis.h"

/** @brief Log a problem that ends the capture, and pass its notice on. */
static Notice Report(ILogger& logger, const Notice& notice, std::string_view cause)
{
    LogNotice(logger, notice, cause);
    return notice;
}

/** @brief Log one of the steps in which an image is captured. */
static void LogStep(ILogger& logger, std::string_view event, size_t number)
{
    LogEvent(logger, LogLevel::Info, event, {{.key = "number", .sValue = std::to_string(number)}});
}

/** @brief Report when the disk has too little space for another image. */
static std::optional<Notice> CheckDiskSpace(const LiveCapturePorts& ports)
{
    const uint64_t availableBytes = ports.store.GetAvailableBytes();
    if (availableBytes >= CLiveCapture::MINIMUM_FREE_BYTES)
    {
        return std::nullopt;
    }

    return Report(ports.logger, DiskSpaceLow{.availableBytes = availableBytes}, std::format("less than {} bytes", CLiveCapture::MINIMUM_FREE_BYTES));
}

namespace
{
/**
 * @brief The light for one image. It goes off with this object at the latest, so an exception does not leave it on.
 */
class CImageLight final
{
public:
    /**
     * @param ports Hold the light, which stays as it is for now, and the logger.
     * @param observer Told each time that the light was turned on or off.
     * @param number Number of the image.
     */
    CImageLight(const LiveCapturePorts& ports, ICaptureObserver& observer, size_t number) noexcept
        : m_ports{ports},
          m_observer{observer},
          m_number{number}
    {
    }

    ~CImageLight()
    {
        try
        {
            static_cast<void>(TurnOff());
        }
        catch (const std::exception&)
        {
            // The exception that ends the capture is already on its way, and a second one would end the program.
        }
    }

    CImageLight(const CImageLight&) = delete;
    CImageLight& operator=(const CImageLight&) = delete;
    CImageLight(CImageLight&&) = delete;
    CImageLight& operator=(CImageLight&&) = delete;

    /**
     * @brief Turn the light on.
     * @return Nothing, or the problem when it does not respond.
     */
    [[nodiscard]] std::optional<Notice> TurnOn()
    {
        if (const std::expected<void, std::string> result = m_ports.light.TurnOn(); !result)
        {
            return Report(m_ports.logger, LightNotResponding{}, result.error());
        }

        m_bOn = true;
        LogStep(m_ports.logger, "light_on", m_number);
        m_observer.OnLightChanged(true);
        return std::nullopt;
    }

    /**
     * @brief Turn the light off when it is on, and try that only once.
     * @return Nothing, or the problem when it does not respond.
     */
    [[nodiscard]] std::optional<Notice> TurnOff()
    {
        if (!std::exchange(m_bOn, false))
        {
            return std::nullopt;
        }

        if (const std::expected<void, std::string> result = m_ports.light.TurnOff(); !result)
        {
            return Report(m_ports.logger, LightNotResponding{}, result.error());
        }

        LogStep(m_ports.logger, "light_off", m_number);
        m_observer.OnLightChanged(false);
        return std::nullopt;
    }

private:
    const LiveCapturePorts& m_ports;
    ICaptureObserver& m_observer;
    const size_t m_number;
    bool m_bOn = false;
};

/**
 * @brief What came of asking the camera for one image.
 */
struct Shot
{
    std::optional<cv::Mat> image; ///< The image, or nothing when there is none
    LocalTime requestedAt;        ///< When the camera was asked for the image
    std::optional<Notice> notice; ///< Last problem, which may have come after the image
};

/**
 * @brief What all images of one capture have in common.
 */
struct CaptureTask
{
    IConnectedCamera& camera;     ///< Camera that captures them
    std::string sSerialNumber;    ///< Serial number of the camera
    std::filesystem::path folder; ///< Full path of the folder that they are saved in
    VerdictBasis basis;           ///< What they are judged with
};

/**
 * @brief The images of one capture on their way from the camera to the list. It keeps none of them, because together they could fill the memory.
 */
class CImageSeries final
{
public:
    /**
     * @param ports What the capture uses outside the program.
     * @param observer Told each time that the light was turned on or off.
     * @param session List that gets the images, empty at first.
     * @param log Counts the images.
     * @param task What the images have in common.
     */
    CImageSeries(const LiveCapturePorts& ports, ICaptureObserver& observer, CInspectionSession& session, CInspectionLog& log, CaptureTask task)
        : m_ports{ports},
          m_observer{observer},
          m_session{session},
          m_log{log},
          m_task{std::move(task)}
    {
    }

    /**
     * @brief Capture, save and inspect one image.
     * @return Nothing, or the last problem, after which no image may follow.
     */
    [[nodiscard]] std::optional<Notice> CaptureNext()
    {
        if (std::optional<Notice> diskSpaceLow = CheckDiskSpace(m_ports))
        {
            return diskSpaceLow;
        }

        const size_t number = m_session.GetItems().size() + 1;
        const Shot shot = TakeShot(number);
        if (!shot.image)
        {
            return shot.notice;
        }

        // A light that stayed on does not cost the image, and a problem with the disk came after it.
        std::optional<Notice> notSaved = SaveAndInspect(shot, number);
        return notSaved ? notSaved : shot.notice;
    }

private:
    /** @brief Capture one image, with the light on only for as long as that takes. */
    [[nodiscard]] Shot TakeShot(size_t number)
    {
        CImageLight light{m_ports, m_observer, number};
        Shot shot;
        shot.notice = light.TurnOn();
        if (shot.notice)
        {
            return shot;
        }

        shot.requestedAt = m_ports.clock.Now();
        std::expected<cv::Mat, CameraError> image = ReceiveImage(number);
        if (image)
        {
            shot.image = std::move(*image);
        }
        else
        {
            shot.notice = Report(m_ports.logger, ImageNotArrived{.capturedCount = number - 1}, image.error().sCause);
        }

        if (std::optional<Notice> stillOn = light.TurnOff())
        {
            shot.notice = std::move(stillOn);
        }

        return shot;
    }

    /** @brief Ask the camera for an image and wait for it. */
    [[nodiscard]] std::expected<cv::Mat, CameraError> ReceiveImage(size_t number)
    {
        if (const std::expected<void, CameraError> requested = m_task.camera.RequestImage(); !requested)
        {
            return std::unexpected{requested.error()};
        }

        LogStep(m_ports.logger, "image_requested", number);
        std::expected<cv::Mat, CameraError> image = m_task.camera.WaitForImage(CLiveCapture::IMAGE_TIMEOUT);
        if (image)
        {
            LogStep(m_ports.logger, "image_received", number);
        }

        return image;
    }

    /** @brief Save an image, judge it and then add it to the list, or report that it cannot be saved. */
    [[nodiscard]] std::optional<Notice> SaveAndInspect(const Shot& shot, size_t number)
    {
        const std::expected<std::filesystem::path, StorageFailure> file = m_ports.store.Save(m_task.folder, m_task.sSerialNumber, number, *shot.image);
        if (!file)
        {
            return Report(m_ports.logger, ImageNotSaved{.folder = file.error().folder}, file.error().sCause);
        }

        m_session.Append({.file = *file,
                          .sName = file->filename().string(),
                          .truth = std::nullopt,
                          .capturedAt = shot.requestedAt,
                          .result = inspection::Judge(shot.image, m_task.basis.pReference.get(), m_task.basis.sensitivity)});
        m_log.CountImage();
        return std::nullopt;
    }

    const LiveCapturePorts& m_ports;
    ICaptureObserver& m_observer;
    CInspectionSession& m_session;
    CInspectionLog& m_log;
    const CaptureTask m_task;
};
} // namespace

/**
 * @brief Connect to the camera, unless a stop came or the disk has too little space.
 * @param ports What the capture uses outside the program.
 * @param camera Camera to connect to.
 * @param stopToken Checked before and after the connecting, and during it as well.
 * @return The connected camera, or the problem, which is nothing when a stop ended it.
 */
static std::expected<std::unique_ptr<IConnectedCamera>, std::optional<Notice>> Connect(const LiveCapturePorts& ports, const CameraDescriptor& camera, const std::stop_token& stopToken)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected{std::nullopt};
    }

    if (std::optional<Notice> diskSpaceLow = CheckDiskSpace(ports))
    {
        return std::unexpected{std::move(diskSpaceLow)};
    }

    std::expected<std::unique_ptr<IConnectedCamera>, CameraError> connection = ports.camera.Connect(camera, CLiveCapture::CONNECT_TIMEOUT, stopToken);
    // Asked again instead of looking for `Stopped`, because the stop may have come too late for the connecting.
    if (stopToken.stop_requested())
    {
        return std::unexpected{std::nullopt};
    }

    if (!connection)
    {
        return std::unexpected{Report(ports.logger, CameraNotConnected{.sCameraName = GetCameraName(camera)}, connection.error().sCause)};
    }

    return std::move(*connection);
}

CLiveCapture::CLiveCapture(CInspectionSession& liveSession, const CCurrentBasis& basis, const LiveCapturePorts& ports)
    : m_session{liveSession},
      m_basis{basis},
      m_ports{ports}
{
}

CaptureOutcome CLiveCapture::Run(const CameraDescriptor& camera, ICaptureObserver& observer, std::stop_token stopToken)
{
    // Read before the connecting, which can take long, because the folder is named after the start.
    const LocalTime startedAt = m_ports.clock.Now();
    const VerdictBasis basis = m_basis.Get();
    CInspectionLog log{m_ports.logger, "capture", {.key = "camera", .sValue = GetCameraName(camera)}, basis};
    const std::expected<std::unique_ptr<IConnectedCamera>, std::optional<Notice>> connection = Connect(m_ports, camera, stopToken);
    if (!connection)
    {
        return {.notice = connection.error()};
    }

    m_session.Replace({});
    // After `Replace`, which removes the basis. Results without one cannot be saved.
    static_cast<void>(m_session.BeginRun(basis));
    const std::expected<std::filesystem::path, StorageFailure> folder = m_ports.store.CreateFolder(startedAt, GetCameraName(camera));
    if (!folder)
    {
        return {.notice = Report(m_ports.logger, ImageNotSaved{.folder = folder.error().folder}, folder.error().sCause)};
    }

    observer.OnCaptureStarted(*folder);
    CImageSeries series{m_ports, observer, m_session, log, {.camera = **connection, .sSerialNumber = camera.sSerialNumber, .folder = *folder, .basis = basis}};
    std::optional<Notice> notice;
    while (!notice && !stopToken.stop_requested())
    {
        notice = series.CaptureNext();
    }

    return {.capturedCount = m_session.GetItems().size(), .notice = notice};
}
