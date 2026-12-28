#include "FakeSystem.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <utility>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

static CFakeSystem* g_pSystem = nullptr;

// The linker prefers this definition over the one in the SDK, so no unit test can reach a real camera.
StApi::IStSystemReleasable* StApi::CreateIStSystem(EStSystemVendor_t /*vendor*/, EStInterfaceType_t /*interfaceMask*/)
{
    if (g_pSystem == nullptr)
    {
        throw std::logic_error("the test needs a CFakeSystem");
    }
    return g_pSystem->Open();
}

CFakeSystem::CFakeSystem(std::initializer_list<std::reference_wrapper<CFakeCamera>> cameras)
    : m_cameras(cameras)
{
    ON_CALL(m_system, GetInterfaceCount).WillByDefault([this] { return m_listedInterfaces; });
    ON_CALL(m_system, UpdateInterfaceList).WillByDefault([this] {
        const uint32_t previousInterfaces = std::exchange(m_listedInterfaces, static_cast<uint32_t>(m_cameras.size()));
        return m_listedInterfaces != previousInterfaces;
    });
    ON_CALL(m_system, GetIStInterface).WillByDefault([this](size_t index) { return m_cameras.at(index).get().GetInterface(); });
    ON_CALL(m_system, Release).WillByDefault([this] {
        for (const CFakeCamera& camera : m_cameras)
        {
            EXPECT_FALSE(camera.IsNetworkInUse()) << "The system was released before its camera.";
        }
        m_bOpen = false;
    });
    g_pSystem = this;
}

CFakeSystem::~CFakeSystem()
{
    EXPECT_FALSE(m_bOpen) << "The system was not released.";
    g_pSystem = nullptr;
}

StApi::IStSystemReleasable* CFakeSystem::Open()
{
    EXPECT_FALSE(m_bOpen) << "The system was opened again before it was released.";
    if (m_onOpen)
    {
        m_onOpen();
    }
    m_listedInterfaces = static_cast<uint32_t>(m_cameras.size());
    m_bOpen = true;
    return &m_system;
}

void CFakeSystem::SetOnOpen(std::function<void()> onOpen)
{
    m_onOpen = std::move(onOpen);
}

void CFakeSystem::AddInterface(CFakeCamera& camera)
{
    m_cameras.emplace_back(camera);
}
