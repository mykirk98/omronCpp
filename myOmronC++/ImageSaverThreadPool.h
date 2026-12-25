#pragma once

#include "ImageProcess.h"
#include "Logger.h"
#include "ThreadSafeQueue.h"
#include <atomic>
#include <string>
#include <thread>
#include <vector>

/* @brief This class manages a pool of threads for saving images. */
class CImageSaverThreadPool
{
public:
    /*	@brief CImageSaverThreadPool constructor
        @param threadCount : Number of threads in the pool
        @brief rootDir : Root directory where images will be saved */
    CImageSaverThreadPool(size_t threadCount, const std::string& rootDir, std::shared_ptr<CThreadSafeQueue<FrameData>> pQueue, std::shared_ptr<CLogger> logger);
    /* @brief CImageSaverThreadPool destructor */
    ~CImageSaverThreadPool();

    /* @brief Start the thread pool */
    void Start();
    /* @brief Stop the thread pool */
    void Stop();

protected:
private:
    /* @brief WorkerLoop function */
    void WorkerLoop();

    /* @brief Thread pool for saving images */
    std::vector<std::thread> m_workers;
    /* @brief FrameQueue object for managing image frames */
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue;
    /* @brief Flag to indicate whether the thread pool is running */
    std::atomic<bool> m_running;
    /* @brief Root directory where images will be saved */
    std::string m_strRootDir;

    std::shared_ptr<CLogger> m_logger;
};