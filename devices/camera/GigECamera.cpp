#include "GigECamera.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <stop_token>
#include <string>
#include <utility>

#include <spdlog/logger.h>

#include "ImageProcess.h"

static constexpr std::chrono::seconds PAUSE_BEFORE_ATTEMPT{1};

// Settings that this computer keeps for each connection; the camera does not know them.
static constexpr const char* LINK_COMMAND_TIMEOUT = "LinkCommandTimeout";
static constexpr const char* LINK_COMMAND_RETRY_COUNT = "LinkCommandRetryCount";
static constexpr double SHORT_COMMAND_TIMEOUT_US = 200'000;
static constexpr int64_t SHORT_COMMAND_RETRY_COUNT = 1;

/**
 * @brief Describe why a connection failed.
 * @param exception What the SDK reported
 * @param stopToken Tells whether the caller stopped waiting
 * @return Failure for the caller
 */
static CameraFailure MakeFailure(const GenICam::GenericException& exception, const std::stop_token& stopToken)
{
    // A caller that stopped waiting does not count the end of the last attempt as a failure.
    const CameraFailureKind kind = stopToken.stop_requested() ? CameraFailureKind::Stopped : CameraFailureKind::Failed;
    return CameraFailure{.kind = kind, .sCause = exception.GetDescription()};
}

void ShortenWaitForAnswers(IStDevice& device)
{
    GenApi::INodeMap* pNodeMap = device.GetLocalIStPort()->GetINodeMap();
    GenApi::CIntegerPtr(pNodeMap->GetNode(LINK_COMMAND_RETRY_COUNT))->SetValue(SHORT_COMMAND_RETRY_COUNT);
    GenApi::CFloatPtr(pNodeMap->GetNode(LINK_COMMAND_TIMEOUT))->SetValue(SHORT_COMMAND_TIMEOUT_US);
}

CGigECamera::CGigECamera(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger)
    : m_pInterface(nullptr),
      m_sRootDir(sRootDir),
      m_pICommandTriggerSoftware(nullptr),
      m_sSerialNumber(""),
      m_sUDFName(""),
      m_pLogger(pLogger)
{
}

CGigECamera::~CGigECamera()
{
    if (m_pDevice.IsValid())
    {
        try
        {
            // An unplugged camera answers none of the commands that end the connection, and the SDK would wait several seconds for each.
            ShortenWaitForAnswers(*m_pDevice);
        }
        catch (const GenICam::GenericException& e)
        {
            m_pLogger->warn("[{}] Cannot shorten {} and {}: {}", m_sUDFName, LINK_COMMAND_RETRY_COUNT, LINK_COMMAND_TIMEOUT, e.GetDescription());
        }
    }
    StopAcquisition();
    // Without a stream no image can come while the members that receive it are destroyed. Unlike `Reset`, the end of this variable throws nothing.
    const CIStDataStreamPtr pDataStream(m_pDataStream.Move());
}

std::expected<void, CameraFailure> CGigECamera::Initialize(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    if (const std::expected<void, CameraFailure> connected = Connect(pInterface, deviceIndex, timeout, stopToken); !connected)
    {
        return connected;
    }

    try
    {
        SetUpSoftwareTrigger();
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e, stopToken));
    }
    m_pLogger->info("[{}] initialized successfully.", m_sUDFName);
    return {};
}

std::expected<void, CameraFailure> CGigECamera::Connect(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout, std::stop_token stopToken, const Pause& pause)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
    }

    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    try
    {
        m_pInterface = pInterface;
        m_pLogger->info("Device {} : {} connecting...", deviceIndex, m_pInterface->GetIStDeviceInfo(deviceIndex)->GetDisplayName().c_str());
        CGigEUtil::UpdateDeviceIPAddress(m_pInterface, deviceIndex, m_sUDFName, m_pLogger);
        if (const std::expected<void, CameraFailure> connected = ConnectToDevice(deadline, stopToken, pause); !connected)
        {
            return connected;
        }
        m_pLogger->info("Device {} : {} connected. User define name is \"{}\"", deviceIndex, m_pDevice->GetIStDeviceInfo()->GetDisplayName().c_str(), GetUserDefinedName());

        m_sSerialNumber = m_pDevice->GetIStDeviceInfo()->GetSerialNumber().c_str();
        m_pDataStream = m_pDevice->CreateIStDataStream(0);
        RegisterCallback(m_pDataStream, &CGigECamera::OnStCallbackMethod, this);
        return {};
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e, stopToken));
    }
}

std::expected<void, CameraFailure> CGigECamera::ConnectToDevice(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken, const Pause& pause)
{
    const GenApi::CIntegerPtr pForcedAddress(m_pInterface->GetIStPort()->GetINodeMap()->GetNode(GEV_DEVICE_FORCE_IP_ADDRESS));
    const int64_t deviceIPAddress = pForcedAddress->GetValue();
    // A search selects other cameras, so the node does not keep showing this address.
    const std::string sDeviceIPAddress = pForcedAddress->ToString().c_str();

    const auto waitForAttempt = [this, deadline, &stopToken, &pause] {
        const std::chrono::steady_clock::time_point end = std::min(std::chrono::steady_clock::now() + PAUSE_BEFORE_ATTEMPT, deadline);
        if (!pause)
        {
            return CGigEUtil::WaitUntil(end, stopToken);
        }
        m_pInterface = pause(end);
        return !stopToken.stop_requested();
    };

    // The camera disappears for a while after its address changes.
    while (waitForAttempt())
    {
        CIStDevicePtr pDevice(m_pInterface == nullptr ? nullptr : CGigEUtil::CreateIStDeviceByIPAddress(m_pInterface, deviceIPAddress));
        if (stopToken.stop_requested())
        {
            break;
        }
        if (pDevice.IsValid())
        {
            m_pDevice.Reset(pDevice.Move());
            return {};
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("A device with an IP address of {} could not be found.", sDeviceIPAddress)});
        }
    }
    return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
}

void CGigECamera::SetUpSoftwareTrigger()
{
    GenApi::CNodeMapPtr pINodeMap(m_pDevice->GetRemoteIStPort()->GetINodeMap());
    CNodeMapUtil::SetTriggerMode(pINodeMap, TRIGGER_SELECTOR_FRAME_START, TRIGGER_MODE_ON, TRIGGER_SOURCE_SOFTWARE);
    m_pICommandTriggerSoftware = pINodeMap->GetNode(TRIGGER_SOFTWARE);
    if (!m_pICommandTriggerSoftware.IsValid())
    {
        throw RUNTIME_EXCEPTION("The camera has no command %s.", TRIGGER_SOFTWARE);
    }
}

std::expected<void, std::string> CGigECamera::StartAcquisition()
{
    try
    {
        // Start the image acquisition of the host(PC) side.
        m_pDataStream->StartAcquisition();
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(std::string{e.GetDescription()});
    }
    m_bReceiving = true;

    try
    {
        // Start the image acquisition of the camera side.
        m_pDevice->AcquisitionStart();
    }
    catch (const GenICam::GenericException& e)
    {
        StopReceiving();
        return std::unexpected(std::string{e.GetDescription()});
    }
    m_pLogger->info("[{}] Acquisition started successfully.", m_sUDFName);
    return {};
}

void CGigECamera::StopAcquisition()
{
    if (!m_bReceiving)
    {
        return;
    }

    bool bCameraStopped = false;
    try
    {
        // Stop the image acquisition of the camera side.
        m_pDevice->AcquisitionStop();
        bCameraStopped = true;
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->warn("[{}] Stop acquisition error: {}", m_sUDFName, e.GetDescription());
    }

    // The host side stops even if the camera does not answer any more.
    if (StopReceiving() && bCameraStopped)
    {
        m_pLogger->info("[{}] Acquisition stopped successfully.", m_sUDFName);
    }
}

bool CGigECamera::StopReceiving()
{
    try
    {
        // Stop the image acquisition of the host(PC) side.
        m_pDataStream->StopAcquisition();
        m_bReceiving = false;
        return true;
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->warn("[{}] Stop receiving error: {}", m_sUDFName, e.GetDescription());
        return false;
    }
}

void CGigECamera::FreeRunCapture()
{
    // A while loop for acquiring data and checking status.
    // Here, the acquisition runs until it reaches the assigned numbers of frames.
    while (m_pDataStream->IsGrabbing())
    {
        // Retrieve the buffer pointer of image data with a timeout of 5000ms.
        CIStStreamBufferPtr pStreamBuffer(m_pDataStream->RetrieveBuffer(5000));
        // Check if the acquired data contains image data.
        if (pStreamBuffer->GetIStStreamBufferInfo()->IsImagePresent())
        {
            // If yes, we create a IStImage object for further image handling.
            IStImage* pImage = pStreamBuffer->GetIStImage();
        }
    }
}

void CGigECamera::ExecuteTrigger()
{
    m_pICommandTriggerSoftware->Execute();
}

void CGigECamera::SetFrameQueue(std::shared_ptr<CThreadSafeQueue<FrameData>> pFrameQueue)
{
    m_pFrameQueue = pFrameQueue;
}

void CGigECamera::SetBufferHandler(BufferHandler onBuffer)
{
    m_onBuffer = std::move(onBuffer);
}

IStDevice& CGigECamera::GetDevice() noexcept
{
    return *m_pDevice;
}

const std::string& CGigECamera::GetUserDefinedName()
{
    return m_sUDFName;
}

const std::string& CGigECamera::GetSerialNumber()
{
    return m_sSerialNumber;
}

void CGigECamera::OnStCallbackMethod(IStCallbackParamBase* pIStCallbackParamBase, void* pContext)
{
    if (pContext)
    {
        // pContext is a pointer to the CGigECamera instance
        static_cast<CGigECamera*>(pContext)->OnCallback(pIStCallbackParamBase);
        // NOTE: static_cast is used here to convert the void pointer back to CGigECamera pointer
    }
}

void CGigECamera::OnCallback(IStCallbackParamBase* pCallbackParam)
{
    try
    {
        if (pCallbackParam->GetCallbackType() != StCallbackType_GenTLEvent_DataStreamNewBuffer)
        {
            return;
        }

        IStDataStream* pDataStream = dynamic_cast<IStCallbackParamGenTLEventNewBuffer*>(pCallbackParam)->GetIStDataStream();
        const CIStStreamBufferPtr pStreamBuffer(pDataStream->RetrieveBuffer(0));
        if (!pStreamBuffer->GetIStStreamBufferInfo()->IsImagePresent())
        {
            m_pLogger->warn("[{}] No image present in the buffer.", m_sUDFName);
            return;
        }

        if (m_onBuffer)
        {
            m_onBuffer(*pStreamBuffer);
        }
        else
        {
            QueueImage(pStreamBuffer);
        }
        // Logged last, so that an image whose details cannot be read is not lost.
        m_pLogger->debug(CImageProcess::PrintFrameInfo(pStreamBuffer, m_sUDFName));
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->error("[{}] Callback Exception: {}", m_sUDFName, e.GetDescription());
    }
    catch (const std::exception& e)
    {
        m_pLogger->error("[{}] Callback Exception: {}", m_sUDFName, e.what());
    }
}

void CGigECamera::QueueImage(const CIStStreamBufferPtr& pStreamBuffer)
{
    if (!m_pFrameQueue)
    {
        return;
    }

    IStImage* pImage = pStreamBuffer->GetIStImage();
    FrameData frame;
    // The SDK writes later frames into the stream buffer as soon as the callback ends.
    frame.pImage.reset(CreateIStImageBuffer());
    frame.pImage->CopyImage(pImage);
    frame.sSerialNumber = GetSerialNumber();
    frame.frameID = pStreamBuffer->GetIStStreamBufferInfo()->GetFrameID();
    frame.sCameraName = GetUserDefinedName();
    frame.bMono = GetIStPixelFormatInfo(pImage->GetImagePixelFormat())->IsMono();
    m_pFrameQueue->Push(std::move(frame));
}

// Example usage of CGigECamera class
/*
    CStApiAutoInit stApiAutoInit;
    CIStSystemPtr pSystem(CreateIStSystem(StSystemVendor_Default, StInterfaceType_GigEVision));

    CGigECamera camera;
    if (camera.Initialize(pSystem->GetIStInterface(1), 0))
    {
        camera.StartAcquisition();
        camera.ExecuteTrigger(); // software trigger, once per image
        camera.StopAcquisition();
    }
*/
