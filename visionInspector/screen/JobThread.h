#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <queue>
#include <stop_token>
#include <thread>

#include "ILogger.h"

/**
 * @brief Thread that runs jobs one at a time, in the order they were posted. The only place that catches exceptions nobody expected.
 */
class CJobThread final
{
public:
    /** @brief Work to do, which gets a token that tells when to stop. */
    using Job = std::function<void(std::stop_token)>;
    /** @brief What to do when a job let an exception out. */
    using FailureHandler = std::function<void()>;

    /**
     * @param logger Logger for the exceptions that jobs let out, which must outlive this object.
     */
    explicit CJobThread(ILogger& logger);
    ~CJobThread();

    CJobThread(const CJobThread&) = delete;
    CJobThread& operator=(const CJobThread&) = delete;
    CJobThread(CJobThread&&) = delete;
    CJobThread& operator=(CJobThread&&) = delete;

    /**
     * @brief Run a job once, after all jobs posted before it, unless `RequestStop` or `Shutdown` was called.
     * @param job Work to do on the job thread. It runs even when it was stopped before its turn.
     * @param onFailure Called on the job thread after an exception of the job was logged, before the next job runs.
     * @return Source that stops this job only, before its turn or while it runs.
     */
    std::stop_source Post(Job job, FailureHandler onFailure);

    /**
     * @brief Stop every job and let the waiting ones still have their turn, as `Shutdown` does, but without waiting for any.
     */
    void RequestStop() noexcept;

    /**
     * @brief Stop every job, let the waiting ones have their turn, and wait until the last one ended.
     */
    void Shutdown();

private:
    /** @brief Job that waits for its turn. */
    struct PostedJob
    {
        Job job;                     ///< Work to do
        FailureHandler onFailure;    ///< What to do when the work lets an exception out
        std::stop_source stopSource; ///< Stops this job only
    };

    /**
     * @brief Run the jobs until `RequestStop` was called and none waits.
     * @param shutdownToken Stopped when `RequestStop` is called, which `Shutdown` does too.
     */
    void RunJobs(const std::stop_token& shutdownToken);

    /**
     * @brief Wait for the next job and take it out of the queue.
     * @param shutdownToken Stopped when `RequestStop` is called.
     * @return The job, or nothing when `RequestStop` was called and none waits.
     */
    [[nodiscard]] std::optional<PostedJob> TakeNextJob(const std::stop_token& shutdownToken);

    ILogger& m_logger;
    std::mutex m_mutex;
    std::condition_variable_any m_jobPosted;
    std::queue<PostedJob> m_waitingJobs; ///< Guarded by `m_mutex`
    std::jthread m_thread;               ///< Last, because it uses the members above as soon as it exists
};
