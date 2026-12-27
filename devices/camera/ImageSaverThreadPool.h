#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <spdlog/fwd.h>

#include "ImageProcess.h"
#include "ThreadSafeQueue.h"

/* @brief This class manages a pool of threads for saving images. */
class CImageSaverThreadPool
{
public:
    /*	@brief CImageSaverThreadPool constructor
        @param threadCount : Number of threads in the pool
        @param sRootDir : Root directory where images will be saved
        @param pQueue : Queue that the images to save arrive in
        @param pLogger : Logger for the saved images and for those that could not be saved, never null */
    CImageSaverThreadPool(size_t threadCount, const std::string& sRootDir, std::shared_ptr<CThreadSafeQueue<FrameData>> pQueue, std::shared_ptr<spdlog::logger> pLogger);
    /* @brief CImageSaverThreadPool destructor */
    ~CImageSaverThreadPool();

    CImageSaverThreadPool(const CImageSaverThreadPool&) = delete;
    CImageSaverThreadPool& operator=(const CImageSaverThreadPool&) = delete;
    CImageSaverThreadPool(CImageSaverThreadPool&&) = delete;
    CImageSaverThreadPool& operator=(CImageSaverThreadPool&&) = delete;

    /* @brief Start the thread pool, unless it is running */
    void Start();
    /* @brief Save the frames that are still waiting, then stop the thread pool */
    void Stop();

protected:
private:
    /* @brief WorkerLoop function */
    void WorkerLoop();

    /* @brief Number of threads in the pool */
    size_t m_threadCount;
    /* @brief Thread pool for saving images */
    std::vector<std::thread> m_workers;
    /* @brief FrameQueue object for managing image frames */
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    /* @brief Flag to indicate whether the thread pool is running */
    std::atomic<bool> m_running;
    /* @brief Root directory where images will be saved */
    std::string m_sRootDir;

    std::shared_ptr<spdlog::logger> m_pLogger;
};