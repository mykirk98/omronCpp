#include "GigECamera.h"

CGigECamera::CGigECamera(std::string sRootDir, std::shared_ptr<CLogger> pLogger)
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

bool CGigECamera::Initialize(IStInterface* pInterface, uint32_t deviceIndex)
{
    try
    {
        m_pInterface = pInterface;
        m_pLogger->Log("Device " + std::to_string(deviceIndex) + " : " + std::string(m_pInterface->GetIStDeviceInfo(deviceIndex)->GetDisplayName()) + " connecting...\n");
        CGigEUtil::UpdateDeviceIPAddress(m_pInterface, deviceIndex, m_sUDFName, m_pLogger);

        GenApi::CIntegerPtr pGevDeviceForceIPAddress(m_pInterface->GetIStPort()->GetINodeMap()->GetNode(GEV_DEVICE_FORCE_IP_ADDRESS));
        const int64_t deviceIPAddress = pGevDeviceForceIPAddress->GetValue();

        for (size_t i = 0; i < 30; ++i)
        {
#ifdef _WIN32
            Sleep(1000); // 1000 ms
#else
            usleep(1000 * 1000); // 1000 * 1000 us
#endif
            IStDeviceReleasable* pDeviceReleasable(CGigEUtil::CreateIStDeviceByIPAddress(m_pInterface, deviceIPAddress));
            if (pDeviceReleasable != NULL)
            {
                m_pDevice.Reset(pDeviceReleasable);
                break;
            }
        }
        if (!m_pDevice.IsValid())
        {
            throw RUNTIME_EXCEPTION("A device with an IP address of %s could not be found.", pGevDeviceForceIPAddress->ToString().c_str());
        }
        m_pLogger->Log("Device " + std::to_string(deviceIndex) + " : " + std::string(m_pDevice->GetIStDeviceInfo()->GetDisplayName()) + " connected." + " User define name is \"" + GetUserDefinedName() + "\"");

        m_sSerialNumber = m_pDevice->GetIStDeviceInfo()->GetSerialNumber().c_str();
        // Get the INodeMap interface pointer for the camera settings.
        GenApi::CNodeMapPtr pINodeMap(m_pDevice->GetRemoteIStPort()->GetINodeMap());
        // Set the TriggerSelector to FrameStart.
        CNodeMapUtil::SetTriggerMode(pINodeMap, TRIGGER_SELECTOR_FRAME_START, TRIGGER_MODE_ON, TRIGGER_SOURCE_SOFTWARE);
        // Set the ICommand interface pointer for the TriggerSoftware node.
        m_pICommandTriggerSoftware = pINodeMap->GetNode(TRIGGER_SOFTWARE);

        m_pDataStream = m_pDevice->CreateIStDataStream(0);

        RegisterCallback(m_pDataStream, &CGigECamera::OnStCallbackMethod, this);

        m_pLogger->Log("[" + m_sUDFName + "] initialized successfully.");
        return true;
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->Log("[" + m_sUDFName + "] Initialization error: " + std::string(e.GetDescription()));
        return false;
    }
}

void CGigECamera::StartAcquisition()
{
    try
    {
        // Start the image acquisition of the host(PC) side.
        m_pDataStream->StartAcquisition();
        // Start the image acquisition of the camera side.
        m_pDevice->AcquisitionStart();
        m_pLogger->Log("[" + m_sUDFName + "] Acquisition started successfully.");
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->Log("[" + m_sUDFName + "] Start acquisition error: " + std::string(e.GetDescription()));
    }
}

void CGigECamera::StopAcquisition()
{
    try
    {
        // Stop the image acquisition of the camera side.
        m_pDevice->AcquisitionStop();
        // Stop the image acquisition of the host(PC) side.
        m_pDataStream->StopAcquisition();
        m_pLogger->Log("[" + m_sUDFName + "] Acquisition stopped successfully.");
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->Log("[" + m_sUDFName + "] Stop acquisition error: " + std::string(e.GetDescription()));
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

void CGigECamera::SetCVMatQueue(std::shared_ptr<CThreadSafeQueue<cv::Mat>> pCVMatQueue)
{
    m_pCVMatQueue = pCVMatQueue;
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
        // Check callback type. Only NewBuffer event is handled in here
        if (pCallbackParam->GetCallbackType() == StCallbackType_GenTLEvent_DataStreamNewBuffer)
        {
            IStCallbackParamGenTLEventNewBuffer* pNewBufferParam = dynamic_cast<IStCallbackParamGenTLEventNewBuffer*>(pCallbackParam);
            // NOTE: dynamic_cast downcasts the callback parameter safely.

            // Get the IStDataStream interface pointer from the received callback parameter.
            IStDataStream* pDataStream = pNewBufferParam->GetIStDataStream();

            // Retrieve the buffer that the callback reported.
            CIStStreamBufferPtr pStreamBuffer(pDataStream->RetrieveBuffer(0));

            // Check if the acquired data contains image data.
            if (pStreamBuffer->GetIStStreamBufferInfo()->IsImagePresent())
            {
                // If yes, we create a IStImage object for further image handling.
                IStImage* pImage = pStreamBuffer->GetIStImage();
                const EStPixelFormatNamingConvention_t pixelFormat = pImage->GetImagePixelFormat();
                const IStPixelFormatInfo* const pPixelFormatInfo = GetIStPixelFormatInfo(pixelFormat);

                m_pLogger->Log(CImageProcess::PrintFrameInfo(pStreamBuffer, m_sUDFName));

                FrameData frame;
                frame.pImage = pImage;
                frame.sSerialNumber = GetSerialNumber();
                frame.frameID = pStreamBuffer->GetIStStreamBufferInfo()->GetFrameID();
                frame.sCameraName = GetUserDefinedName();
                frame.bMono = pPixelFormatInfo->IsMono();

                // Push the frame data into the frame queue for further processing.
                if (m_pFrameQueue)
                    m_pFrameQueue->Push(frame);

                Mat mat = CImageProcess::ConvertToMat(pImage);
                if (m_pCVMatQueue)
                    m_pCVMatQueue->Push(mat);

                m_pLogger->Log("[" + m_sUDFName + "] CV::Mat Queue size: " + std::to_string(m_pCVMatQueue->Size()));
#ifdef _WIN32
                Sleep(75);
#else
                usleep(75 * 1000); // 75 ms
#endif
            }
            else
            {
                m_pLogger->Log("[" + m_sUDFName + "] No image present in the buffer.");
            }
        }
    }
    catch (const GenICam::GenericException& e)
    {
        m_pLogger->Log("[" + m_sUDFName + "] Callback Exception: " + std::string(e.GetDescription()));
    }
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
