#include "GigECamera.h"

#include <chrono>
#include <thread>
#include <utility>

#include <spdlog/logger.h>

#include "ImageProcess.h"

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
    StopAcquisition();
}

std::expected<void, CameraFailure> CGigECamera::Initialize(IStInterface* pInterface, uint32_t deviceIndex)
{
    try
    {
        m_pInterface = pInterface;
        m_pLogger->info("Device {} : {} connecting...", deviceIndex, m_pInterface->GetIStDeviceInfo(deviceIndex)->GetDisplayName().c_str());
        CGigEUtil::UpdateDeviceIPAddress(m_pInterface, deviceIndex, m_sUDFName, m_pLogger);
        ConnectToDevice();
        m_pLogger->info("Device {} : {} connected. User define name is \"{}\"", deviceIndex, m_pDevice->GetIStDeviceInfo()->GetDisplayName().c_str(), GetUserDefinedName());

        m_sSerialNumber = m_pDevice->GetIStDeviceInfo()->GetSerialNumber().c_str();
        SetUpSoftwareTrigger();
        m_pDataStream = m_pDevice->CreateIStDataStream(0);
        RegisterCallback(m_pDataStream, &CGigECamera::OnStCallbackMethod, this);

        m_pLogger->info("[{}] initialized successfully.", m_sUDFName);
        return {};
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Failed, .sCause = e.GetDescription()});
    }
}

void CGigECamera::ConnectToDevice()
{
    const GenApi::CIntegerPtr pForcedAddress(m_pInterface->GetIStPort()->GetINodeMap()->GetNode(GEV_DEVICE_FORCE_IP_ADDRESS));
    const int64_t deviceIPAddress = pForcedAddress->GetValue();

    // The camera disappears for a while after its address changes.
    for (size_t i = 0; i < 30; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        if (IStDeviceReleasable* const pDevice = CGigEUtil::CreateIStDeviceByIPAddress(m_pInterface, deviceIPAddress))
        {
            m_pDevice.Reset(pDevice);
            break;
        }
    }
    if (!m_pDevice.IsValid())
    {
        throw RUNTIME_EXCEPTION("A device with an IP address of %s could not be found.", pForcedAddress->ToString().c_str());
    }
}

void CGigECamera::SetUpSoftwareTrigger()
{
    GenApi::CNodeMapPtr pINodeMap(m_pDevice->GetRemoteIStPort()->GetINodeMap());
    CNodeMapUtil::SetTriggerMode(pINodeMap, TRIGGER_SELECTOR_FRAME_START, TRIGGER_MODE_ON, TRIGGER_SOURCE_SOFTWARE);
    m_pICommandTriggerSoftware = pINodeMap->GetNode(TRIGGER_SOFTWARE);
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
        if (pStreamBuffer->GetIStStreamBufferInfo()->IsImagePresent())
        {
            QueueImage(pStreamBuffer);
        }
        else
        {
            m_pLogger->warn("[{}] No image present in the buffer.", m_sUDFName);
        }
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->error("[{}] Callback Exception: {}", m_sUDFName, e.GetDescription());
    }
}

void CGigECamera::QueueImage(const CIStStreamBufferPtr& pStreamBuffer)
{
    IStImage* pImage = pStreamBuffer->GetIStImage();
    if (m_pFrameQueue)
    {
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
    // Logged last, so that an image whose details cannot be read is not lost.
    m_pLogger->debug(CImageProcess::PrintFrameInfo(pStreamBuffer, m_sUDFName));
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
