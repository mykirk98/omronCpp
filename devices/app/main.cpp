#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <utility>

#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/stdout_sinks.h>

#include "GigEManager.h"
#include "HomePath.h"
#include "config.h"

/**
 * @brief Create the logger that shows every message down to the details of each frame on the standard output.
 * @param pLogThread Thread that writes the messages, which must outlive the logger
 * @return Logger that never makes the caller wait, not even a callback of the SDK
 */
static std::shared_ptr<spdlog::logger> CreateConsoleLogger(std::shared_ptr<spdlog::details::thread_pool> pLogThread)
{
    auto pLogger = std::make_shared<spdlog::async_logger>("captureConsole", std::make_shared<spdlog::sinks::stdout_sink_mt>(), std::move(pLogThread), spdlog::async_overflow_policy::overrun_oldest);
    pLogger->set_level(spdlog::level::debug);
    return pLogger;
}

int main()
{
    const char* pszHome = std::getenv("HOME");
    if (pszHome == nullptr)
    {
        std::cerr << "HOME is not set, so the save directory cannot be resolved.\n";
        return -1;
    }

    constexpr size_t QUEUED_MESSAGES = 8192;
    const auto pLogThread = std::make_shared<spdlog::details::thread_pool>(QUEUED_MESSAGES, 1);
    CGigEManager manager{path::ExpandHome(HOME_PC_DIRECTORY, pszHome), CreateConsoleLogger(pLogThread)};

    if (!manager.Initialize())
    {
        std::cerr << "Failed to initialize cameras.\n";
        return -1;
    }

    manager.StartAll();

    for (int i = 0; i < 5; ++i)
    {
        manager.TriggerSingle("5MP_1");
        manager.TriggerSingle("5MP_2");
        manager.TriggerSingle("2MP_1");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
    manager.StopAll();
    return 0;
}