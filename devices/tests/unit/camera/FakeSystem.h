#pragma once

#include <functional>
#include <initializer_list>
#include <vector>

#include <gmock/gmock.h>

#include "FakeCamera.h"
#include "StApiMocks.h"

/**
 * @brief System of the SDK with one network interface for each camera, simulated in memory. While it exists, the code under test searches it instead of the real network.
 */
class CFakeSystem final
{
public:
    /**
     * @param cameras Cameras, one at each network interface, which must outlive the system
     */
    explicit CFakeSystem(std::initializer_list<std::reference_wrapper<CFakeCamera>> cameras);
    ~CFakeSystem();

    CFakeSystem(const CFakeSystem&) = delete;
    CFakeSystem& operator=(const CFakeSystem&) = delete;
    CFakeSystem(CFakeSystem&&) = delete;
    CFakeSystem& operator=(CFakeSystem&&) = delete;

    /**
     * @brief Hand the system out, which fails the test unless it was released after the last time.
     * @return System for the code under test
     */
    StApi::IStSystemReleasable* Open();

    /**
     * @brief Run code whenever the system is opened, which is when the SDK searches the network, such as code that requests a stop or throws.
     * @param onOpen Runs on the thread that opens the system, before it gets the system
     */
    void SetOnOpen(std::function<void()> onOpen);

private:
    const std::vector<std::reference_wrapper<CFakeCamera>> m_cameras;
    testing::NiceMock<CMockSystem> m_system;
    std::function<void()> m_onOpen;
    bool m_bOpen{false};
};
