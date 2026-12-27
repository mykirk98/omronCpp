#include "WaitUntil.h"

#include <thread>

bool WaitUntil(const std::function<bool()>& isTrue, std::chrono::seconds limit)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + limit;
    while (!isTrue())
    {
        if (std::chrono::steady_clock::now() > deadline)
        {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }

    return true;
}
