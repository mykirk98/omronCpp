#pragma once

#include <StApi_TL.h>

#include "GigEUtil.h"
#include "ImageProcess.h"
#include "Logger.h"
#include "NodeMapUtil.h"
#include "ThreadSafeQueue.h"
#include "config.h"

using namespace StApi;

class CGigECamera
{
public:
    explicit CGigECamera(std::string sRootDir, std::shared_ptr<CLogger> pLogger);
    ~CGigECamera();

    CGigECamera(const CGigECamera&) = delete;
    CGigECamera& operator=(const CGigECamera&) = delete;
    CGigECamera(CGigECamera&&) = delete;
    CGigECamera& operator=(CGigECamera&&) = delete;

    bool Initialize(IStInterface* pInterface, uint32_t deviceIndex);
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
    static void OnStCallbackMethod(IStCallbackParamBase* pIStCallbackParamBase, void* pContext);
    void OnCallback(IStCallbackParamBase* pCallbackParam);
    void ConnectToDevice();
    void SetUpSoftwareTrigger();
    void QueueImage(const CIStStreamBufferPtr& pStreamBuffer);

    IStInterface* m_pInterface;      // GigE interface pointer
    CIStDevicePtr m_pDevice;         // Camera device pointer
    CIStDataStreamPtr m_pDataStream; // Data stream pointer

    GenApi::CCommandPtr m_pICommandTriggerSoftware;
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    std::shared_ptr<CThreadSafeQueue<cv::Mat>> m_pCVMatQueue;

    std::string m_sRootDir;
    std::string m_sSerialNumber;
    std::string m_sUDFName;

    std::shared_ptr<CLogger> m_pLogger; // Logger for logging camera events
};