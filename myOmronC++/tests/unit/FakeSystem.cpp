#include "FakeSystem.h"

#include <stdexcept>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

using testing::Return;

static StApi::IStSystemReleasable* g_pSystem = nullptr;

// The linker prefers this definition over the one in the SDK, so no unit test can reach a real camera.
StApi::IStSystemReleasable* StApi::CreateIStSystem(EStSystemVendor_t /*vendor*/, EStInterfaceType_t /*interfaceMask*/)
{
    if (g_pSystem == nullptr)
    {
        throw std::logic_error("the test needs a CFakeSystem");
    }
    return g_pSystem;
}

CFakeSystem::CFakeSystem(CFakeCamera& camera)
{
    ON_CALL(m_system, GetInterfaceCount).WillByDefault(Return(1));
    ON_CALL(m_system, GetIStInterface).WillByDefault(Return(camera.GetInterface()));
    ON_CALL(m_system, Release).WillByDefault([&camera] {
        EXPECT_FALSE(camera.IsConnected()) << "The system was released before its camera.";
    });
    g_pSystem = &m_system;
}

CFakeSystem::~CFakeSystem()
{
    g_pSystem = nullptr;
}
