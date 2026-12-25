#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

#include "GigEManager.h"
#include "HomePath.h"
#include "config.h"

int main()
{
    const char* pszHome = std::getenv("HOME");
    if (pszHome == nullptr)
    {
        std::cerr << "HOME is not set, so the save directory cannot be resolved.\n";
        return -1;
    }

    std::shared_ptr<ThreadSafeQueue<std::string>> pathQueue = std::make_shared<ThreadSafeQueue<std::string>>();
    // std::shared_ptr<PathQueue> pathQueue = std::make_shared<PathQueue>();
    // GigEManager manager(saveRootDir, pathQueue);
    GigEManager manager(path::ExpandHome(HOME_PC_DIRECTORY, pszHome));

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
        // manager.TriggerSingle("5MP_3");
        // manager.TriggerSingle("5MP_4");
        // manager.TriggerSingle("12MP_1");
        // manager.TriggerSingle("12MP_2");
        manager.TriggerSingle("2MP_1");
        // manager.TriggerSingle("2MP_2");
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
    manager.StopAll();
    return 0;
}