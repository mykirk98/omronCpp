#pragma once

#include "GigECamera.h"
#include "ImageSaverThreadPool.h"
#include "Logger.h"
#include "ThreadSafeQueue.h"
#include <map>
#include <memory>
#include <thread>
#include <vector>

/*  @brief CGigEManager class for managing multiple GigE Workers. */
class CGigEManager
{
public:
    /*  @brief Constructor for CGigEManager. */
    explicit CGigEManager(std::string sRootDir);
    /*  @brief Destructor for CGigEManager. */
    ~CGigEManager();

    CGigEManager(const CGigEManager&) = delete;
    CGigEManager& operator=(const CGigEManager&) = delete;
    CGigEManager(CGigEManager&&) = delete;
    CGigEManager& operator=(CGigEManager&&) = delete;

    /*  @brief Initialize the CGigEManager and its workers. */
    bool Initialize();
    /*  @brief Start all GigE Workers. */
    void StartAll();
    /*  @brief Stop all GigE Workers. */
    void StopAll();
    // TODO: TriggerAll(), later with PTP support for parallel triggering
    /*	@brief Trigger single GigE Worker by index.
    @param iIndex The index of the GigE Worker to trigger. */
    void TriggerSingle(int iIndex);
    /*	@brief Trigger single GigE Worker by camera name.
    @param sCameraName The name of the camera to trigger. */
    void TriggerSingle(const std::string& sCameraName);

protected:
private:
    void CameraLoop(std::shared_ptr<CGigECamera> pCamera);
    /*	@brief Initialize StApi */
    CStApiAutoInit m_stApiAutoInit;
    /*  @brief Print the status of all GigE Workers. */
    CIStSystemPtr m_pSystem;
    /*	@brief vector of CGigECamera objects representing the GigE cameras. */
    std::vector<std::shared_ptr<CGigECamera>> m_cameras;
    /*	@brief Map of CGigECamera objects indexed by camera name. */
    std::map<std::string, std::shared_ptr<CGigECamera>> m_cameraMap;
    /*	@brief Vector of threads for running GigE camera loops.*/
    std::vector<std::thread> m_threads;

    /*	@brief Flag to indicate whether the CGigEManager is running. */
    std::atomic<bool> m_running;
    /*	@brief Base path to save images. */
    std::string m_sRootDir;

    /*	@brief Frame queue for managing image frames. */
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    /* @brief CVMat queue for managing OpenCV Mat images. */
    std::shared_ptr<CThreadSafeQueue<cv::Mat>> m_pCVMatQueue;
    /*	@brief Thread pool for saving images. */
    std::shared_ptr<CImageSaverThreadPool> m_pImageSaverThreadPool;
    /*	@brief Logger thread for logging messages. */
    std::shared_ptr<CLogger> m_pLogger;
};