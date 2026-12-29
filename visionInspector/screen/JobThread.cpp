#include "JobThread.h"

#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

#include "ILogger.h"
#include "LogEvent.h"

/** @brief Log an exception that nobody expected. */
static void LogUnexpectedError(ILogger& logger, const std::string& sCause)
{
    LogEvent(logger, LogLevel::Error, "unexpected_error", {{.key = "cause", .sValue = sCause}});
}

/** @brief Call a function and log the exception it lets out, and tell whether it let none out. */
static bool TryCall(ILogger& logger, const std::function<void()>& function)
{
    try
    {
        function();
        return true;
    }
    catch (const std::exception& e)
    {
        LogUnexpectedError(logger, e.what());
    }
    catch (...)
    {
        LogUnexpectedError(logger, "not a std::exception");
    }

    return false;
}

CJobThread::CJobThread(ILogger& logger)
    : m_logger{logger},
      m_thread{[this](const std::stop_token& shutdownToken) { RunJobs(shutdownToken); }}
{
}

CJobThread::~CJobThread()
{
    Shutdown();
}

std::stop_source CJobThread::Post(Job job, FailureHandler onFailure)
{
    std::stop_source stopSource;
    {
        const std::scoped_lock lock{m_mutex};
        if (m_thread.get_stop_token().stop_requested())
        {
            return stopSource;
        }

        m_waitingJobs.push({.job = std::move(job), .onFailure = std::move(onFailure), .stopSource = stopSource});
    }
    m_jobPosted.notify_one();

    return stopSource;
}

void CJobThread::RequestStop() noexcept
{
    m_thread.request_stop();
}

void CJobThread::Shutdown()
{
    RequestStop();
    if (m_thread.joinable())
    {
        m_thread.join();
    }
}

void CJobThread::RunJobs(const std::stop_token& shutdownToken)
{
    while (std::optional<PostedJob> next = TakeNextJob(shutdownToken))
    {
        // Stops the job when `RequestStop` is called, or right here when it was called before the job's turn.
        const std::stop_callback stopOnShutdown{shutdownToken, [&next] { next->stopSource.request_stop(); }};

        if (!TryCall(m_logger, [&next] { next->job(next->stopSource.get_token()); }))
        {
            // Nobody else would catch an exception of this call, and the next job must still run.
            TryCall(m_logger, next->onFailure);
        }
    }
}

std::optional<CJobThread::PostedJob> CJobThread::TakeNextJob(const std::stop_token& shutdownToken)
{
    std::unique_lock lock{m_mutex};
    if (!m_jobPosted.wait(lock, shutdownToken, [this] { return !m_waitingJobs.empty(); }))
    {
        return std::nullopt;
    }

    PostedJob next = std::move(m_waitingJobs.front());
    m_waitingJobs.pop();
    return next;
}
