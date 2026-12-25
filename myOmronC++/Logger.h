#pragma once

#include "ThreadSafeQueue.h"
#include <atomic>
#include <memory>
#include <string>
#include <thread>

class CLogger
{
public:
    CLogger();
    ~CLogger();

    void Start();
    void Stop();

    void Log(const std::string& sMessage);

protected:
private:
    void Run();

    std::atomic<bool> m_running;
    std::thread m_thread;
    CThreadSafeQueue<std::string> m_logQueue;
};