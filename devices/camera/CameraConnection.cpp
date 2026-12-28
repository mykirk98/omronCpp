#include "CameraConnection.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <opencv2/core.hpp>

#include "CameraFailure.h"
#include "GigECamera.h"
#include "GigEUtil.h"
#include "ImageProcess.h"
#include "ThreadSafeQueue.h"

static constexpr std::chrono::milliseconds PAUSE_BEFORE_SEARCH{200};

/**
 * @brief Place in the lists of the SDK where a camera is until the next search.
 */
struct CameraPosition
{
    StApi::IStInterface* pInterface = nullptr; ///< Network interface that found the camera
    uint32_t deviceIndex = 0;                  ///< Position in the list of the interface
};

/**
 * @brief Look for a camera among those that the last search found.
 * @param system System with the network interfaces
 * @param sSerialNumber Serial number of the camera
 * @return Where the camera is, or nothing when the search did not find it
 * @throws GenICam::GenericException when a camera cannot be read
 */
static std::optional<CameraPosition> GetPosition(StApi::IStSystem& system, const std::string& sSerialNumber)
{
    for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount(); ++interfaceIndex)
    {
        StApi::IStInterface* pInterface = system.GetIStInterface(interfaceIndex);
        for (uint32_t deviceIndex = 0; deviceIndex < pInterface->GetDeviceCount(); ++deviceIndex)
        {
            if (sSerialNumber == pInterface->GetIStDeviceInfo(deviceIndex)->GetSerialNumber().c_str())
            {
                return CameraPosition{.pInterface = pInterface, .deviceIndex = deviceIndex};
            }
        }
    }
    return std::nullopt;
}

static void SearchNetworks(StApi::IStSystem& system)
{
    // A network interface that appeared after the system was opened is not in its list yet.
    system.UpdateInterfaceList();
    for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount(); ++interfaceIndex)
    {
        system.GetIStInterface(interfaceIndex)->UpdateDeviceList();
    }
}

/**
 * @brief Find a camera, and search the networks again for as long as it is not there.
 * @param system System that has just been opened
 * @param sSerialNumber Serial number of the camera
 * @param deadline Moment after which no further search begins
 * @param stopToken Ends the wait early, once the search that is under way has ended
 * @return Where the camera is, or why it was not found
 * @throws GenICam::GenericException when a function of the SDK fails
 */
static std::expected<CameraPosition, CameraFailure> WaitForCamera(StApi::IStSystem& system, const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
{
    // Opening the system has already searched every network.
    std::optional<CameraPosition> position = GetPosition(system, sSerialNumber);
    while (!position)
    {
        if (!CGigEUtil::WaitUntil(std::min(std::chrono::steady_clock::now() + PAUSE_BEFORE_SEARCH, deadline), stopToken))
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
        }
        SearchNetworks(system);
        position = GetPosition(system, sSerialNumber);
        if (!position && std::chrono::steady_clock::now() >= deadline)
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("The camera {} could not be found.", sSerialNumber)});
        }
    }
    return *position;
}

/**
 * @brief Convert an image to 8 bits with 1 channel, or with 3 channels in the order blue, green, red.
 * @param frame Image that the camera sent
 * @return Copy that does not need the SDK any more
 * @throws GenICam::GenericException when the SDK cannot convert the format of the camera
 */
static cv::Mat ConvertFrame(const FrameData& frame)
{
    StApi::CIStImageBufferPtr pBuffer(StApi::CreateIStImageBuffer());
    CImageProcess::ConvertPixelFormat(frame.pImage->GetIStImage(), frame.bMono, pBuffer);
    const StApi::IStImage* pImage = pBuffer->GetIStImage();
    // The SDK may fill the end of each row up with bytes that belong to no pixel.
    const cv::Mat view(static_cast<int>(pImage->GetImageHeight()), static_cast<int>(pImage->GetImageWidth()), frame.bMono ? CV_8UC1 : CV_8UC3, pImage->GetImageBuffer(), pImage->GetImageLinePitch());
    return view.clone();
}

static CameraFailure MakeFailure(const GenICam::GenericException& exception)
{
    return CameraFailure{.kind = CameraFailureKind::Failed, .sCause = exception.GetDescription()};
}

/**
 * @brief Use of the SDK for one camera, which ends in the order that the SDK needs. Its functions throw the exceptions of the SDK.
 */
class CCameraConnection::CSession final
{
public:
    /**
     * @param pLogger Logger for the progress of the camera, never null
     */
    explicit CSession(std::shared_ptr<spdlog::logger> pLogger)
        : m_camera("", std::move(pLogger))
    {
        m_camera.SetFrameQueue(m_pFrameQueue);
    }

    /**
     * @brief Connect to a camera and start receiving its images.
     * @param sSerialNumber Serial number of the camera
     * @param deadline Moment after which no further attempt begins
     * @param stopToken Ends the connecting early, once the attempt that is under way has ended
     * @return Nothing, or the failure, after which the session is of no use
     * @throws GenICam::GenericException when the networks cannot be searched
     */
    std::expected<void, CameraFailure> Connect(const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
    {
        const std::expected<CameraPosition, CameraFailure> position = WaitForCamera(*m_pSystem, sSerialNumber, deadline, stopToken);
        if (!position)
        {
            return std::unexpected(position.error());
        }

        const std::chrono::milliseconds timeLeft = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (const std::expected<void, CameraFailure> connected = m_camera.Initialize(position->pInterface, position->deviceIndex, timeLeft, stopToken); !connected)
        {
            return connected;
        }
        if (const std::expected<void, std::string> started = m_camera.StartAcquisition(); !started)
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::Failed, .sCause = started.error()});
        }
        return {};
    }

    /**
     * @brief Ask the camera for one image and drop every image that came before.
     * @throws GenICam::GenericException when the camera cannot be asked
     */
    void Trigger()
    {
        // The image may come before the command has ended.
        m_pFrameQueue->Clear();
        m_camera.ExecuteTrigger();
    }

    /**
     * @brief Wait for the next image.
     * @param timeout Longest time to wait
     * @return The image as `ConvertFrame` returns it, or nothing when none came
     * @throws GenICam::GenericException when the SDK cannot convert the image
     */
    std::optional<cv::Mat> WaitForImage(std::chrono::milliseconds timeout)
    {
        FrameData frame;
        if (!m_pFrameQueue->PopWithTimeout(frame, timeout))
        {
            return std::nullopt;
        }
        return ConvertFrame(frame);
    }

private:
    // Destroyed from the last to the first: the camera before its system, and everything of the SDK before its end.
    StApi::CStApiAutoInit m_stApi;
    StApi::CIStSystemPtr m_pSystem{StApi::CreateIStSystem(StApi::StSystemVendor_Default, StApi::StInterfaceType_GigEVision)};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    CGigECamera m_camera;
};

CCameraConnection::CCameraConnection(std::unique_ptr<CSession> pSession) noexcept
    : m_pSession(std::move(pSession))
{
}

CCameraConnection::~CCameraConnection() = default;

std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> CCameraConnection::Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
    }

    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    std::unique_ptr<CSession> pSession;
    std::expected<void, CameraFailure> connected;
    try
    {
        pSession = std::make_unique<CSession>(std::move(pLogger));
        connected = pSession->Connect(sSerialNumber, deadline, stopToken);
    }
    catch (const GenICam::GenericException& e)
    {
        connected = std::unexpected(MakeFailure(e));
    }

    // For a caller that stopped waiting, it does not matter how the last attempt ended.
    if (stopToken.stop_requested())
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
    }
    if (!connected)
    {
        return std::unexpected(connected.error());
    }
    return std::unique_ptr<CCameraConnection>{new CCameraConnection{std::move(pSession)}};
}

std::expected<void, CameraFailure> CCameraConnection::Trigger()
{
    try
    {
        m_pSession->Trigger();
        return {};
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e));
    }
}

std::expected<cv::Mat, CameraFailure> CCameraConnection::WaitForImage(std::chrono::milliseconds timeout)
{
    try
    {
        std::optional<cv::Mat> image = m_pSession->WaitForImage(timeout);
        if (!image)
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("No image came within {}.", timeout)});
        }
        return *std::move(image);
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e));
    }
}
