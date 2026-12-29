#include "FakeSystem.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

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
    ON_CALL(m_system, GetInterfaceCount).WillByDefault([this] {
        const CPortCall call;
        return static_cast<uint32_t>(m_listedCameras.size());
    });
    ON_CALL(m_system, UpdateInterfaceList).WillByDefault([this] {
        const CPortCall call;
        ListInterfaces();
        return true;
    });
    ON_CALL(m_system, GetIStInterface).WillByDefault([this](size_t index) {
        const CPortCall call;
        return m_listedCameras.at(index).get().GetInterface();
    });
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
    const CPortCall call;
    EXPECT_FALSE(m_bOpen) << "The system was opened again before it was released.";
    if (m_onOpen)
    {
        m_onOpen();
    }
    ListInterfaces();
    for (CFakeCamera& camera : m_listedCameras)
    {
        camera.UpdateList();
    }
    m_bOpen = true;
    return &m_system;
}

void CFakeSystem::SetOnOpen(std::function<void()> onOpen)
{
    m_onOpen = std::move(onOpen);
}

bool CFakeSystem::IsOpen() const noexcept
{
    return m_bOpen;
}

void CFakeSystem::AddInterface(CFakeCamera& camera)
{
    m_cameras.emplace_back(camera);
}

void CFakeSystem::RemoveInterface(const CFakeCamera& camera)
{
    std::erase_if(m_cameras, [&camera](const CFakeCamera& other) { return &other == &camera; });
}

void CFakeSystem::ListInterfaces()
{
    for (CFakeCamera& camera : m_listedCameras)
    {
        camera.SetInterfaceListed(false);
    }
    m_listedCameras = m_cameras;
    for (CFakeCamera& camera : m_listedCameras)
    {
        camera.SetInterfaceListed(true);
    }
}
