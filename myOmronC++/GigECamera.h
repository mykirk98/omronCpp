#pragma once

#include <StApi_TL.h>

#include "GigEUtil.h"
#include "ImageProcess.h"
#include "Logger.h"
#include "NodeMapUtil.h"
#include "ThreadSafeQueue.h"
#include "config.h"
#ifdef _WIN32
#include <windows.h> // for Sleep
#else
#include <unistd.h> // for sleep/usleep
#endif

using namespace StApi;

class CGigECamera
{
public:
    explicit CGigECamera(std::string rootDir, std::shared_ptr<CLogger> logger);
    ~CGigECamera();

    bool Initialize(IStInterface* pInterface, uint32_t iFaceDeviceIdx);
    void StartAcquisition();
    void StopAcquisition();

    void FreeRunCapture();

    void ExecuteTrigger();

    void SetFrameQueue(std::shared_ptr<CThreadSafeQueue<FrameData>> pFrameQueue);

    void SetCVMatQueue(std::shared_ptr<CThreadSafeQueue<cv::Mat>> pCVMatQueue);

    const std::string& GetUserDefinedName();
    const std::string& GetSerialNumber();

protected:
private:
    static void OnStCallbackMethod(IStCallbackParamBase* pIStCallbackParamBase, void* pvContext);
    void OnCallback(IStCallbackParamBase* pCallbackParam);

    IStInterface* m_pInterface;      // GigE interface pointer
    CIStDevicePtr m_pDevice;         // Camera device pointer
    CIStDataStreamPtr m_pDataStream; // Data stream pointer

    GenApi::CCommandPtr m_pICommandTriggerSoftware;
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    std::shared_ptr<CThreadSafeQueue<cv::Mat>> m_pCVMatQueue;

    std::string m_strRootDir;
    std::string m_strSerialNumber;
    std::string m_strUDFName;

    std::shared_ptr<CLogger> m_logger; // Logger for logging camera events
};