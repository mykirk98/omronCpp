#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

#include <StApi_TL.h>
#include <spdlog/fwd.h>

#include "CameraFailure.h"
#include "GigEUtil.h"
#include "NodeMapUtil.h"
#include "ThreadSafeQueue.h"
#include "config.h"

using namespace StApi;

constexpr std::chrono::seconds CONNECT_TIMEOUT{30};

/**
 * @brief Give up within half a second on each command that a camera does not answer from now on.
 * @param device Connection to the camera, which keeps this until it ends
 * @throws GenICam::GenericException when a setting of the connection cannot be changed
 */
void ShortenWaitForAnswers(IStDevice& device);

class CGigECamera
{
public:
    using BufferHandler = std::function<void(IStStreamBuffer& buffer)>;
    using Pause = std::function<IStInterface*(std::chrono::steady_clock::time_point end)>;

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
     * @param timeout Time after which no further attempt to connect begins
     * @param stopToken Ends the connecting early, once the attempt that is under way has ended
     * @return Nothing, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<void, CameraFailure> Initialize(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout = CONNECT_TIMEOUT, std::stop_token stopToken = {});
    /**
     * @brief Connect to a camera and leave its trigger as it is.
     * @param pInterface Network interface that found the camera
     * @param deviceIndex Position of the camera in the list of the interface
     * @param timeout Time after which no further attempt to connect begins
     * @param stopToken Ends the connecting early, once the attempt that is under way has ended
     * @param pause Waits before each attempt until `end` or until the stop, and returns the same network interface again, or null while the system does not list it; needed only when others use the interface meanwhile
     * @return Nothing, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<void, CameraFailure> Connect(IStInterface* pInterface, uint32_t deviceIndex, std::chrono::milliseconds timeout, std::stop_token stopToken, const Pause& pause = {});
    /**
     * @brief Make the connected camera wait for `ExecuteTrigger` before each image.
     * @throws GenICam::GenericException when a setting of the trigger cannot be changed or the camera has no software trigger
     */
    void SetUpSoftwareTrigger();
    /**
     * @brief Start receiving the images that the camera captures from now on.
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

    /**
     * @brief Hand each buffer that holds an image to a function instead of the frame queue. Call this before connecting.
     * @param onBuffer Runs on the thread of the SDK, which overwrites the buffer afterwards
     */
    void SetBufferHandler(BufferHandler onBuffer);

    /**
     * @brief Get the connection to the camera, once connecting has succeeded.
     * @return Connection, which ends with this object
     */
    [[nodiscard]] IStDevice& GetDevice() noexcept;

    const std::string& GetUserDefinedName();
    const std::string& GetSerialNumber();

protected:
private:
    static void OnStCallbackMethod(IStCallbackParamBase* pIStCallbackParamBase, void* pContext);
    void OnCallback(IStCallbackParamBase* pCallbackParam);
    [[nodiscard]] std::expected<void, CameraFailure> ConnectToDevice(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken, const Pause& pause);
    bool StopReceiving();
    void QueueImage(const CIStStreamBufferPtr& pStreamBuffer);

    IStInterface* m_pInterface;      // GigE interface pointer
    CIStDevicePtr m_pDevice;         // Camera device pointer
    CIStDataStreamPtr m_pDataStream; // Data stream pointer
    bool m_bReceiving{false};        // Whether this computer waits for images

    GenApi::CCommandPtr m_pICommandTriggerSoftware;
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    BufferHandler m_onBuffer; // Gets the images instead of the queue, if there is one

    std::string m_sRootDir;
    std::string m_sSerialNumber;
    std::string m_sUDFName;

    std::shared_ptr<spdlog::logger> m_pLogger; // Logger for logging camera events
};