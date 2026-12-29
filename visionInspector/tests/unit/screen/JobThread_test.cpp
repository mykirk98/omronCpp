#include "JobThread.h"

#include <latch>
#include <numeric>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "ScreenTestTools.h"
#include "WaitUntil.h"

using testing::Each;
using testing::ElementsAre;
using testing::IsEmpty;

// In every test the variables that jobs use come before the job thread, so they are destroyed after it ended.

/** @brief Fail the test, because its jobs let no exception out. */
static void FailTest()
{
    ADD_FAILURE() << "a job let an exception out";
}

/** @brief Wait until a job is stopped. */
static void WaitForStop(const std::stop_token& stopToken)
{
    std::latch stopped{1};
    const std::stop_callback onStop{stopToken, [&stopped] { stopped.count_down(); }};
    stopped.wait();
}

/**
 * @brief Post a job that lets an exception out and a job that does not, and wait until both ended.
 * @param logger Logger of the job thread.
 * @param failingJob Job that lets an exception out.
 * @return The lines that were logged when `onFailure` was called, then `onFailure` and `next job` in the order they ran.
 */
static std::vector<std::string> RunFailingJob(CFakeLogger& logger, const CJobThread::Job& failingJob)
{
    std::vector<std::string> steps;
    const CJobThread::FailureHandler onFailure = [&logger, &steps] {
        steps = logger.GetLines();
        steps.emplace_back("onFailure");
    };
    CJobThread jobThread{logger};

    jobThread.Post(failingJob, onFailure);
    jobThread.Post([&steps](std::stop_token) { steps.emplace_back("next job"); }, FailTest);
    WaitForJobs(jobThread);

    return steps;
}

TEST(JobThreadTest, shouldRunEveryJobOnceInTheOrderTheyWerePosted)
{
    CFakeLogger logger;
    std::vector<int> ran;
    CJobThread jobThread{logger};

    std::vector<int> posted(100);
    std::iota(posted.begin(), posted.end(), 0);
    for (const int iJob : posted)
    {
        jobThread.Post([&ran, iJob](std::stop_token) { ran.push_back(iJob); }, FailTest);
    }
    WaitForJobs(jobThread);

    EXPECT_EQ(ran, posted);
    EXPECT_THAT(logger.GetLines(), IsEmpty());
}

TEST(JobThreadTest, shouldRunAllJobsOnOneThreadOfItsOwn)
{
    CFakeLogger logger;
    std::vector<std::thread::id> threads;
    CJobThread jobThread{logger};

    for (int i = 0; i < 10; ++i)
    {
        jobThread.Post([&threads](std::stop_token) { threads.push_back(std::this_thread::get_id()); }, FailTest);
    }
    WaitForJobs(jobThread);

    ASSERT_EQ(threads.size(), 10);
    EXPECT_NE(threads.front(), std::this_thread::get_id());
    EXPECT_THAT(threads, Each(threads.front()));
}

TEST(JobThreadTest, shouldRunAJobStoppedBeforeItsTurnWithAStoppedToken)
{
    CFakeLogger logger;
    std::latch stopRequested{1};
    std::vector<bool> stopped;
    const CJobThread::Job recordStop = [&stopped](const std::stop_token& stopToken) { stopped.push_back(stopToken.stop_requested()); };
    const CJobThread::Job holdTheOthers = [&stopRequested, &recordStop](const std::stop_token& stopToken) {
        stopRequested.wait();
        recordStop(stopToken);
    };
    CJobThread jobThread{logger};

    jobThread.Post(holdTheOthers, FailTest);
    jobThread.Post(recordStop, FailTest);
    std::stop_source stopSource = jobThread.Post(recordStop, FailTest);
    jobThread.Post(recordStop, FailTest);
    stopSource.request_stop();
    stopRequested.count_down();
    WaitForJobs(jobThread);

    EXPECT_THAT(stopped, ElementsAre(false, false, true, false));
}

TEST(JobThreadTest, shouldStopTheRunningJobWithoutStoppingTheNext)
{
    CFakeLogger logger;
    std::latch started{1};
    std::vector<bool> stopped;
    const CJobThread::Job recordStop = [&stopped](const std::stop_token& stopToken) { stopped.push_back(stopToken.stop_requested()); };
    const CJobThread::Job runUntilStopped = [&started, &recordStop](const std::stop_token& stopToken) {
        started.count_down();
        WaitForStop(stopToken);
        recordStop(stopToken);
    };
    CJobThread jobThread{logger};

    std::stop_source stopSource = jobThread.Post(runUntilStopped, FailTest);
    jobThread.Post(recordStop, FailTest);
    started.wait();
    stopSource.request_stop();
    WaitForJobs(jobThread);

    EXPECT_THAT(stopped, ElementsAre(true, false));
}

TEST(JobThreadTest, shouldLogAnExceptionThenCallOnFailureThenRunTheNextJob)
{
    CFakeLogger logger;

    const std::vector<std::string> steps = RunFailingJob(logger, [](std::stop_token) { throw std::runtime_error{"out of memory"}; });

    EXPECT_THAT(steps, ElementsAre(R"([error] unexpected_error cause="out of memory")", "onFailure", "next job"));
    EXPECT_EQ(logger.GetLines().size(), 1);
}

TEST(JobThreadTest, shouldTreatAnExceptionOfAnotherTypeTheSame)
{
    CFakeLogger logger;

    const std::vector<std::string> steps = RunFailingJob(logger, [](std::stop_token) { throw 7; });

    EXPECT_THAT(steps, ElementsAre(R"([error] unexpected_error cause="not a std::exception")", "onFailure", "next job"));
    EXPECT_EQ(logger.GetLines().size(), 1);
}

TEST(JobThreadTest, shouldRunTheNextJobWhenOnFailureLetsAnExceptionOut)
{
    CFakeLogger logger;
    bool bNextJobRan = false;
    CJobThread jobThread{logger};

    jobThread.Post([](std::stop_token) { throw std::runtime_error{"first"}; }, [] { throw std::runtime_error{"second"}; });
    jobThread.Post([&bNextJobRan](std::stop_token) { bNextJobRan = true; }, FailTest);
    WaitForJobs(jobThread);

    EXPECT_TRUE(bNextJobRan);
    EXPECT_THAT(logger.GetLines(), ElementsAre("[error] unexpected_error cause=first", "[error] unexpected_error cause=second"));
}

TEST(JobThreadTest, shouldStopEveryJobAndRunTheWaitingOnesOnShutdown)
{
    CFakeLogger logger;
    std::latch started{1};
    std::vector<bool> stopped;
    const CJobThread::Job recordStop = [&stopped](const std::stop_token& stopToken) { stopped.push_back(stopToken.stop_requested()); };
    const CJobThread::Job runUntilStopped = [&started, &recordStop](const std::stop_token& stopToken) {
        started.count_down();
        WaitForStop(stopToken);
        recordStop(stopToken);
    };
    CJobThread jobThread{logger};

    jobThread.Post(runUntilStopped, FailTest);
    jobThread.Post(recordStop, FailTest);
    jobThread.Post(recordStop, FailTest);
    started.wait();
    jobThread.Shutdown();

    EXPECT_THAT(stopped, ElementsAre(true, true, true));
}

TEST(JobThreadTest, shouldWaitOnShutdownUntilTheLastJobEnded)
{
    CFakeLogger logger;

    // Without the wait a job could still end in time by luck, but not in every round.
    for (int i = 0; i < 100; ++i)
    {
        bool bEnded = false;
        CJobThread jobThread{logger};
        jobThread.Post([&bEnded](std::stop_token) { bEnded = true; }, FailTest);
        jobThread.Shutdown();

        ASSERT_TRUE(bEnded);
    }
}

TEST(JobThreadTest, shouldNotRunAJobPostedAfterShutdown)
{
    CFakeLogger logger;
    bool bRan = false;

    {
        CJobThread jobThread{logger};
        jobThread.Shutdown();
        jobThread.Post([&bRan](std::stop_token) { bRan = true; }, FailTest);
        jobThread.Shutdown();
    }

    EXPECT_FALSE(bRan);
}

TEST(JobThreadTest, shouldNotRunAJobPostedWhileShuttingDown)
{
    CFakeLogger logger;
    std::latch started{1};
    bool bRan = false;
    CJobThread jobThread{logger};

    const CJobThread::Job postWhenStopped = [&started, &jobThread, &bRan](const std::stop_token& stopToken) {
        started.count_down();
        WaitForStop(stopToken);
        jobThread.Post([&bRan](std::stop_token) { bRan = true; }, FailTest);
    };
    jobThread.Post(postWhenStopped, FailTest);
    started.wait();
    jobThread.Shutdown();

    EXPECT_FALSE(bRan);
}

TEST(JobThreadTest, shouldStopEveryJobAndRunTheWaitingOnesOnRequestStop)
{
    CFakeLogger logger;
    std::latch started{1};
    std::latch ended{3};
    std::vector<bool> stopped;
    const CJobThread::Job recordStop = [&stopped, &ended](const std::stop_token& stopToken) {
        stopped.push_back(stopToken.stop_requested());
        ended.count_down();
    };
    const CJobThread::Job runUntilStopped = [&started, &recordStop](const std::stop_token& stopToken) {
        started.count_down();
        WaitForStop(stopToken);
        recordStop(stopToken);
    };
    CJobThread jobThread{logger};

    jobThread.Post(runUntilStopped, FailTest);
    jobThread.Post(recordStop, FailTest);
    jobThread.Post(recordStop, FailTest);
    started.wait();
    jobThread.RequestStop();
    // Before `Shutdown`, which would stop them too.
    const bool bEnded = WaitUntil([&ended] { return ended.try_wait(); });
    jobThread.Shutdown();

    EXPECT_TRUE(bEnded);
    EXPECT_THAT(stopped, ElementsAre(true, true, true));
}

TEST(JobThreadTest, shouldNotWaitForTheRunningJobOnRequestStop)
{
    CFakeLogger logger;
    std::latch returned{1};
    bool bReturnedFirst = false;
    CJobThread jobThread{logger};

    // The job gives up after a while, so that the test fails instead of hanging.
    jobThread.Post([&returned, &bReturnedFirst](std::stop_token) { bReturnedFirst = WaitUntil([&returned] { return returned.try_wait(); }); }, FailTest);
    jobThread.RequestStop();
    returned.count_down();
    jobThread.Shutdown();

    EXPECT_TRUE(bReturnedFirst);
}

TEST(JobThreadTest, shouldNotRunAJobPostedAfterRequestStop)
{
    CFakeLogger logger;
    std::latch posted{1};
    std::vector<std::string> ran;
    CJobThread jobThread{logger};

    jobThread.Post([&posted](std::stop_token) { posted.wait(); }, FailTest);
    jobThread.Post([&ran](std::stop_token) { ran.emplace_back("before"); }, FailTest);
    jobThread.RequestStop();
    jobThread.Post([&ran](std::stop_token) { ran.emplace_back("after"); }, FailTest);
    posted.count_down();
    jobThread.Shutdown();

    EXPECT_THAT(ran, ElementsAre("before"));
}

TEST(JobThreadTest, shouldRunTheWaitingJobsBeforeItIsDestroyed)
{
    CFakeLogger logger;
    std::latch started{1};
    bool bRan = false;
    const CJobThread::Job runUntilStopped = [&started](const std::stop_token& stopToken) {
        started.count_down();
        WaitForStop(stopToken);
    };

    {
        CJobThread jobThread{logger};
        jobThread.Post(runUntilStopped, FailTest);
        jobThread.Post([&bRan](std::stop_token) { bRan = true; }, FailTest);
        started.wait();
    }

    EXPECT_TRUE(bRan);
}
