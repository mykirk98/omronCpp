#include "SharedCameraGateway.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFrame.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "ICameraNetwork.h"
#include "IConnectedCamera.h"
#include "ILiveCamera.h"
#include "ILogger.h"
#include "LogEvent.h"
#include "NetworkSurvey.h"
#include "Notice.h"

/** @brief Log that the inspection got a camera or gave it back, with what went wrong on the way if anything did. */
static void LogHandover(ILogger& logger, std::string_view event, const CameraDescriptor& camera, const std::string& sCause = {})
{
    std::vector<LogField> fields{{.key = "camera", .sValue = GetCameraName(camera)}};
    if (!sCause.empty())
    {
        fields.push_back({.key = "cause", .sValue = sCause});
    }

    LogEvent(logger, LogLevel::Info, event, fields);
}

/** @brief Let a camera capture on its own again, and tell why it does not, or nothing when it does. */
static std::string ResumeImages(CCheckedCamera& camera)
{
    try
    {
        const std::expected<void, CameraError> shooting = camera.Shoot(ShootingMode::Continuous);
        return shooting ? std::string{} : shooting.error().sCause;
    }
    catch (const std::exception& error)
    {
        // The camera goes back all the same. No images come from it then, and that is noticed later.
        return error.what();
    }
}

/** @brief Do one part of a destructor, so that the next part follows whatever happens and no exception ends the program. */
static void DoInDestructor(const std::function<void()>& part) noexcept
{
    try
    {
        part();
    }
    catch (const std::exception&)
    {
        // Nobody is left to tell.
    }
}

/** @brief Take the image out of what a camera sent. */
static cv::Mat GetImage(const CameraFrame& frame)
{
    return frame.image;
}

namespace
{
/**
 * @brief A checked camera, which the inspection uses until this object is destroyed.
 */
class CBorrowedCamera final : public IConnectedCamera
{
public:
    /**
     * @param camera Names of the camera.
     * @param lent What `CCameraRoster::Lend` gave.
     * @param roster Gets the camera back; must outlive this object.
     * @param logger Gets a line when the camera goes back; must outlive this object.
     */
    CBorrowedCamera(CameraDescriptor camera, CCheckedCamera& lent, CCameraRoster& roster, ILogger& logger)
        : m_descriptor{std::move(camera)},
          m_camera{lent},
          m_roster{roster},
          m_logger{logger}
    {
    }

    ~CBorrowedCamera() override
    {
        std::string sCause;
        DoInDestructor([this, &sCause] { sCause = ResumeImages(m_camera); });
        // Before others can use the camera, so that the log tells what they do with it later.
        DoInDestructor([this, &sCause] { LogHandover(m_logger, "camera_returned", m_descriptor, sCause); });
        DoInDestructor([this] { m_roster.Return(m_descriptor.sSerialNumber, std::chrono::steady_clock::now()); });
    }

    CBorrowedCamera(const CBorrowedCamera&) = delete;
    CBorrowedCamera& operator=(const CBorrowedCamera&) = delete;
    CBorrowedCamera(CBorrowedCamera&&) = delete;
    CBorrowedCamera& operator=(CBorrowedCamera&&) = delete;

    [[nodiscard]] std::expected<void, CameraError> RequestImage() override
    {
        return m_camera.RequestImage();
    }

    [[nodiscard]] std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) override
    {
        return m_camera.WaitForImage(timeout).transform(GetImage);
    }

private:
    const CameraDescriptor m_descriptor;
    CCheckedCamera& m_camera;
    CCameraRoster& m_roster;
    ILogger& m_logger;
};

/**
 * @brief A camera that is not checked, to which the inspection is connected until this object is destroyed. It keeps capturing on request after that, until it was without power.
 */
class COwnCamera final : public IConnectedCamera
{
public:
    /**
     * @param camera Names of the camera.
     * @param pConnection Connection to the camera, never null.
     * @param roster Told when the camera is disconnected; must outlive this object.
     * @param logger Gets a line when the camera is disconnected; must outlive this object.
     */
    COwnCamera(CameraDescriptor camera, std::unique_ptr<ILiveCamera> pConnection, CCameraRoster& roster, ILogger& logger)
        : m_descriptor{std::move(camera)},
          m_pConnection{std::move(pConnection)},
          m_roster{roster},
          m_logger{logger}
    {
    }

    ~COwnCamera() override
    {
        // First, because the camera workspace may connect to the camera as soon as the list tells that it is free.
        m_pConnection.reset();
        DoInDestructor([this] { LogHandover(m_logger, "camera_returned", m_descriptor); });
        DoInDestructor([this] { m_roster.EndInspection(m_descriptor.sSerialNumber); });
    }

    COwnCamera(const COwnCamera&) = delete;
    COwnCamera& operator=(const COwnCamera&) = delete;
    COwnCamera(COwnCamera&&) = delete;
    COwnCamera& operator=(COwnCamera&&) = delete;

    [[nodiscard]] std::expected<void, CameraError> RequestImage() override
    {
        return m_pConnection->RequestImage();
    }

    [[nodiscard]] std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) override
    {
        return m_pConnection->WaitForImage(timeout).transform(GetImage);
    }

private:
    const CameraDescriptor m_descriptor;
    std::unique_ptr<ILiveCamera> m_pConnection;
    CCameraRoster& m_roster;
    ILogger& m_logger;
};
} // namespace

CSharedCameraGateway::CSharedCameraGateway(ICameraNetwork& network, CCameraRoster& roster, CCameraNoticeBoard& notices, ILogger& logger)
    : m_network{network},
      m_roster{roster},
      m_notices{notices},
      m_logger{logger}
{
}

std::expected<std::vector<CameraDescriptor>, CameraError> CSharedCameraGateway::Find(std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    const std::expected<NetworkSurvey, CameraError> survey = m_network.Find(timeout, stopToken);
    // Asked again instead of looking for `Stopped`, because the stop may have come after the search last asked.
    if (stopToken.stop_requested())
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::Stopped, .sCause = "a stop was requested during the search"}};
    }

    m_roster.ReplaceFound(survey.value_or(NetworkSurvey{}));
    if (!survey || m_roster.IsEmpty())
    {
        m_notices.ShowLogged(CameraNotFound{});
    }
    else
    {
        m_notices.ResolveCameraNotFound();
    }

    return survey.transform([](const NetworkSurvey& found) {
        std::vector<CameraDescriptor> cameras;
        std::ranges::transform(found.cameras, std::back_inserter(cameras), &FoundCamera::camera);
        return cameras;
    });
}

std::expected<std::unique_ptr<IConnectedCamera>, CameraError> CSharedCameraGateway::Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    const std::expected<CCheckedCamera*, LendRefusal> lent = m_roster.Lend(camera.sSerialNumber, deadline, stopToken);
    if (lent)
    {
        // Gives the camera back from here on, whatever happens.
        std::unique_ptr<IConnectedCamera> pBorrowed = std::make_unique<CBorrowedCamera>(camera, **lent, m_roster, m_logger);
        LogHandover(m_logger, "camera_handed_over", camera);
        return (*lent)->Shoot(ShootingMode::OnRequest).transform([&pBorrowed] { return std::move(pBorrowed); });
    }

    switch (lent.error())
    {
    case LendRefusal::NotChecked:
        return ConnectToUnchecked(camera, deadline, std::move(stopToken));
    case LendRefusal::Lost:
        return std::unexpected{CameraError{.kind = CameraErrorKind::Failed, .sCause = "the camera workspace gets no images from the camera any more"}};
    case LendRefusal::TimedOut:
        return std::unexpected{CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "the camera workspace was still connecting to the camera, disconnecting it or using it"}};
    case LendRefusal::Stopped:
        break;
    }

    return std::unexpected{CameraError{.kind = CameraErrorKind::Stopped, .sCause = "a stop was requested while the camera workspace used the camera"}};
}

std::expected<std::unique_ptr<IConnectedCamera>, CameraError> CSharedCameraGateway::ConnectToUnchecked(const CameraDescriptor& camera, std::chrono::steady_clock::time_point deadline, std::stop_token stopToken)
{
    const std::chrono::milliseconds timeLeft = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    std::expected<std::unique_ptr<ILiveCamera>, CameraError> connection = m_network.Open(camera, std::max(timeLeft, std::chrono::milliseconds{0}), std::move(stopToken));
    if (!connection)
    {
        return std::unexpected{connection.error()};
    }

    ILiveCamera& live = **connection;
    // Disconnects the camera and tells the list from here on, whatever happens.
    std::unique_ptr<IConnectedCamera> pOwn = std::make_unique<COwnCamera>(camera, *std::move(connection), m_roster, m_logger);
    m_roster.BeginInspection(camera.sSerialNumber);
    LogHandover(m_logger, "camera_handed_over", camera);
    return live.Shoot(ShootingMode::OnRequest, {}).transform([&pOwn] { return std::move(pOwn); });
}
