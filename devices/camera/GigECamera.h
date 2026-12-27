#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

#include <StApi_TL.h>
#include <spdlog/fwd.h>

#include "CameraFailure.h"
#include "GigEUtil.h"
#include "NodeMapUtil.h"
#include "ThreadSafeQueue.h"
#include "config.h"

using namespace StApi;

class CGigECamera
{
public:
    /**
     * @param sRootDir Folder for the images of the camera
     * @param pLogger Logger for the progress of the camera and for failures that no caller learns of, never null
     */
    explicit CGigECamera(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger);
    ~CGigECamera();

    CGigECamera(const CGigECamera&) = delete;
    CGigECamera& operator=(const CGigECamera&) = delete;
    CGigECamera(CGigECamera&&) = delete;
    CGigECamera& operator=(CGigECamera&&) = delete;

    /**
     * @brief Connect to a camera and make it wait for software triggers.
     * @param pInterface Network interface that found the camera
     * @param deviceIndex Position of the camera in the list of the interface
     * @return Nothing, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<void, CameraFailure> Initialize(IStInterface* pInterface, uint32_t deviceIndex);
    /**
     * @brief Start receiving the images that are triggered from now on.
     * @return Nothing, or the cause of the failure, which is not logged
     */
    [[nodiscard]] std::expected<void, std::string> StartAcquisition();
    /**
     * @brief Stop receiving images if it was started, logging a failure instead of returning it.
     */
    void StopAcquisition();

    void FreeRunCapture();

    void ExecuteTrigger();

    void SetFrameQueue(std::shared_ptr<CThreadSafeQueue<FrameData>> pFrameQueue);

    const std::string& GetUserDefinedName();
    const std::string& GetSerialNumber();

protected:
private:
    static void OnStCallbackMethod(IStCallbackParamBase* pIStCallbackParamBase, void* pContext);
    void OnCallback(IStCallbackParamBase* pCallbackParam);
    void ConnectToDevice();
    void SetUpSoftwareTrigger();
    bool StopReceiving();
    void QueueImage(const CIStStreamBufferPtr& pStreamBuffer);

    IStInterface* m_pInterface;      // GigE interface pointer
    CIStDevicePtr m_pDevice;         // Camera device pointer
    CIStDataStreamPtr m_pDataStream; // Data stream pointer
    bool m_bReceiving{false};        // Whether this computer waits for images

    GenApi::CCommandPtr m_pICommandTriggerSoftware;
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;

    std::string m_sRootDir;
    std::string m_sSerialNumber;
    std::string m_sUDFName;

    std::shared_ptr<spdlog::logger> m_pLogger; // Logger for logging camera events
};