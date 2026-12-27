#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <spdlog/fwd.h>

#include "GigECamera.h"
#include "ImageSaverThreadPool.h"
#include "ThreadSafeQueue.h"

/*  @brief CGigEManager class for managing multiple GigE Workers. */
class CGigEManager
{
public:
    /**
     * @param sRootDir Folder in which each capture gets its own folder for the images of all cameras
     * @param pLogger Logger for the cameras and the image saving, never null
     */
    CGigEManager(std::string sRootDir, std::shared_ptr<spdlog::logger> pLogger);
    /*  @brief Destructor for CGigEManager. */
    ~CGigEManager();

    CGigEManager(const CGigEManager&) = delete;
    CGigEManager& operator=(const CGigEManager&) = delete;
    CGigEManager(CGigEManager&&) = delete;
    CGigEManager& operator=(CGigEManager&&) = delete;

    /*  @brief Find the cameras and connect to them, after stopping and disconnecting those found before. */
    bool Initialize();
    /*  @brief Start all GigE Workers and save their images in a new folder, unless they are running. */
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
    void DisconnectAll();
    void StartImageSaver();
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
    /*	@brief Folder that holds the folder of each capture. */
    std::string m_sRootDir;

    /*	@brief Frame queue for managing image frames. */
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    /*	@brief Thread pool for saving the images of the capture that was started last, null before the first one. */
    std::shared_ptr<CImageSaverThreadPool> m_pImageSaverThreadPool;
    /*	@brief Logger shared with the cameras and the thread pool. */
    std::shared_ptr<spdlog::logger> m_pLogger;
};