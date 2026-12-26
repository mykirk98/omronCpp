#pragma once

#include <StApi_TL.h>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <utility>

using namespace StApi;

/**
 * @brief Deleter for an image buffer that the SDK created.
 */
struct ImageBufferDeleter
{
    /**
     * @brief Give the buffer back to the SDK.
     * @param pBuffer Buffer to release
     */
    void operator()(IStImageBufferReleasable* pBuffer) const
    {
        pBuffer->Release();
    }
};

/**
 * @brief Received image with the details needed to save it.
 */
struct FrameData
{
    std::unique_ptr<IStImageBufferReleasable, ImageBufferDeleter> pImage; ///< Copy of the received image
    std::string sSerialNumber;                                            ///< Serial number of the camera
    uint64_t frameID = 0;                                                 ///< Number that the camera gave the frame
    std::string sCameraName;                                              ///< Name of the camera
    bool bMono = false;                                                   ///< Whether the image is monochrome
};

template <typename T>
class CThreadSafeQueue
{
public:
    void Push(T item)
    {
        // ensure thread safety when pushing an item into the queue
        std::lock_guard<std::mutex> lock(m_mutex);
        // the queue takes the item over
        m_queue.push(std::move(item));
        // notify one waiting consumer that a new item is available
        m_cv.notify_one();
    }

    bool PopWithTimeout(T& item, std::chrono::milliseconds timeout)
    {
        // acquire the mutex to ensure thread-safety when accessing the queue
        std::unique_lock<std::mutex> lock(m_mutex);
        // wait for an item to be available in the queue with a timeout
        if (m_cv.wait_for(lock, timeout, [this]() { return !m_queue.empty(); }))
        {
            // retrieve the front item from the queue
            item = std::move(m_queue.front());
            // remove the front item from the queue
            m_queue.pop();
            return true;
        }
        return false;
    }

    bool IsEmpty() const
    {
        // ensure thread safety when checking if the queue is empty
        std::lock_guard<std::mutex> lock(m_mutex);

        return m_queue.empty();
    }

    size_t Size() const
    {
        // ensure thread safety when getting the size of the queue
        std::lock_guard<std::mutex> lock(m_mutex);

        return m_queue.size();
    }

    void Clear()
    {
        // ensure thread safety when clearing the queue
        std::lock_guard<std::mutex> lock(m_mutex);
        // clear the queue by popping all items
        while (!m_queue.empty())
        {
            m_queue.pop();
        }
        // notify all waiting consumers that the queue has been cleared
        m_cv.notify_all();
    }

protected:
private:
    /* @brief Queue to hold items of type T */
    std::queue<T> m_queue;
    /* @brief Mutex for thread safety */
    mutable std::mutex m_mutex;
    /* @brief condition variable for notifying consumers when a new item is available */
    std::condition_variable m_cv;
};