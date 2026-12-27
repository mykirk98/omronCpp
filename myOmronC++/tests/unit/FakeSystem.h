#pragma once

#include <gmock/gmock.h>

#include "FakeCamera.h"
#include "StApiMocks.h"

/**
 * @brief System of the SDK with one network interface, simulated in memory. While it exists, `CGigEManager` searches it instead of the real network.
 */
class CFakeSystem final
{
public:
    /**
     * @param camera Camera at the network interface, which must outlive the system
     */
    explicit CFakeSystem(CFakeCamera& camera);
    ~CFakeSystem();

    CFakeSystem(const CFakeSystem&) = delete;
    CFakeSystem& operator=(const CFakeSystem&) = delete;
    CFakeSystem(CFakeSystem&&) = delete;
    CFakeSystem& operator=(CFakeSystem&&) = delete;

private:
    testing::NiceMock<CMockSystem> m_system;
};
