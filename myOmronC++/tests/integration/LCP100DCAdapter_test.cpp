#include "LCP100DCAdapter.h"

#include <memory>

#include <gtest/gtest.h>

#include "FakeSerialDevice.h"
#include "ILightController.h"

TEST(LCP100DCAdapterTest, shouldForwardCommandsToController)
{
    const CFakeSerialDevice device;
    const std::unique_ptr<ILightController> pController = std::make_unique<CLCP100DCAdapter>();
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    EXPECT_TRUE(pController->IsOpen());
    EXPECT_TRUE(pController->SetBrightness('1', 60));
    EXPECT_TRUE(pController->TriggerMs('1', 1.0));
    EXPECT_EQ(device.ReadFrames(3), Frame("1D0060") + Frame("1O") + Frame("1F"));
}

TEST(LCP100DCAdapterTest, shouldPassLowercaseOptionToController)
{
    const CFakeSerialDevice device;
    const std::unique_ptr<ILightController> pController = std::make_unique<CLCP100DCAdapter>(true);
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    EXPECT_TRUE(pController->SetBrightness('1', 60));
    EXPECT_EQ(device.ReadFrames(1), Frame("1d0060"));
}

TEST(LCP100DCAdapterTest, shouldReleaseDeviceWhenDestroyed)
{
    const CFakeSerialDevice device;
    const int iNextDescriptor = GetNextDescriptor();
    std::unique_ptr<ILightController> pController = std::make_unique<CLCP100DCAdapter>();
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    pController.reset();

    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}
