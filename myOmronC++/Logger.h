#pragma once

#include "ThreadSafeQueue.h"
#include <atomic>
#include <memory>
#include <string>
#include <thread>

class Logger
{
public:
    Logger();
    ~Logger();

    void Start();
    void Stop();

    void Log(const std::string& message);

protected:
private:
    void Run();

    std::atomic<bool> m_running;
    std::thread m_thread;
    ThreadSafeQueue<std::string> m_logQueue;
};