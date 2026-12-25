#include "Logger.h"

CLogger::CLogger()
    : m_running(false)
{
}

CLogger::~CLogger()
{
    Stop();
}

void CLogger::Start()
{
    if (m_running)
        return;

    m_running = true;
    m_thread = std::thread(&CLogger::Run, this);
}

void CLogger::Stop()
{
    if (!m_running)
        return;

    m_running = false;
    // Push an empty message to unblock the thread if it's waiting
    m_logQueue.Push("");

    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void CLogger::Log(const std::string& sMessage)
{
    m_logQueue.Push(sMessage);
}

void CLogger::Run()
{
    while (m_running)
    {
        std::string sMessage;
        if (m_logQueue.PopWithTimeout(sMessage, std::chrono::milliseconds(100)))
        {
            if (!sMessage.empty())
            {
                std::cout << sMessage << std::endl;
            }
        }
    }

    // Drain remaining messages in the queue
    std::string sMessage;
    while (m_logQueue.PopWithTimeout(sMessage, std::chrono::milliseconds(10)))
    {
        if (!sMessage.empty())
        {
            std::cout << sMessage << std::endl;
        }
    }
}