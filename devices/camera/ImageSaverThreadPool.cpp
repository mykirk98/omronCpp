#include "ImageSaverThreadPool.h"

CImageSaverThreadPool::CImageSaverThreadPool(size_t threadCount, const std::string& sSaveRootDir, std::shared_ptr<CThreadSafeQueue<FrameData>> pQueue, std::shared_ptr<CLogger> pLogger)
    : m_threadCount(threadCount),
      m_running(false),
      m_sRootDir(sSaveRootDir),
      m_pFrameQueue(pQueue)
{
    m_pLogger = pLogger;
}

CImageSaverThreadPool::~CImageSaverThreadPool()
{
    // Ensure all threads are stopped before destruction
    Stop();
}

void CImageSaverThreadPool::Start()
{
    if (m_running.exchange(true))
    {
        return;
    }

    for (size_t i = 0; i < m_threadCount; i++)
    {
        // Create a new thread and add it to the worker pool
        m_workers.emplace_back(&CImageSaverThreadPool::WorkerLoop, this);
        // this : pointer to the current instance of CImageSaverThreadPool
    }
}

void CImageSaverThreadPool::Stop()
{
    // Without its threads nothing would empty the queue, and the wait below would never end.
    if (!m_running)
    {
        return;
    }

    // Wait until the queue is empty before stopping the threads
    while (!m_pFrameQueue->IsEmpty())
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    m_running = false;
    // Clear the queue so that all threads stop and exit gracefully.
    m_pFrameQueue->Clear();

    // iterate through the worker threads and join them
    for (std::vector<std::thread>::iterator worker = m_workers.begin(); worker != m_workers.end(); ++worker)
    {
        // Check if the thread is joinable before joining
        if (worker->joinable())
        {
            worker->join();
        }
    }
    // clear the worker threads vector
    m_workers.clear();
}

void CImageSaverThreadPool::WorkerLoop()
{
    while (m_running)
    {
        FrameData frame;
        if (m_pFrameQueue && m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(200)))
        {
            GenICam::gcstring savePath = CImageProcess::SetSavePath(m_sRootDir, frame.sCameraName, frame.sSerialNumber, frame.frameID);
            try
            {
                CIStImageBufferPtr pBuffer(CreateIStImageBuffer());
                CImageProcess::ConvertPixelFormat(frame.pImage->GetIStImage(), frame.bMono, pBuffer);
                CImageProcess::SaveImage<BMP>(pBuffer, savePath);

                m_pLogger->Log("[ThreadPool] Saved: " + std::string(savePath) + "\t after Queue size:" + std::to_string(m_pFrameQueue->Size()));
            }
            catch (const GenICam::GenericException& e)
            {
                m_pLogger->Log("[ThreadPool] Failed to save " + std::string(savePath) + ": " + std::string(e.GetDescription()));
            }
        }
    }
}