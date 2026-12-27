#include "LCP24100SSAdapter.h"

#include <memory>

#include <gtest/gtest.h>

#include "FakeSerialDevice.h"
#include "ILightController.h"

TEST(LCP24100SSAdapterTest, shouldForwardBrightnessToController)
{
    const CFakeSerialDevice device;
    const std::unique_ptr<ILightController> pController = std::make_unique<CLCP24100SSAdapter>();
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    EXPECT_TRUE(pController->IsOpen());
    EXPECT_TRUE(pController->SetBrightness('2', 60));
    EXPECT_EQ(device.ReadFrames(1), Frame("2P060R"));
}

TEST(LCP24100SSAdapterTest, shouldSetStrobeTimeBeforeTriggering)
{
    const CFakeSerialDevice device;
    const std::unique_ptr<ILightController> pController = std::make_unique<CLCP24100SSAdapter>();
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    EXPECT_TRUE(pController->TriggerMs('2', 5.0));
    EXPECT_EQ(device.ReadFrames(2), Frame("2T500R") + Frame("2F000R"));
}

TEST(LCP24100SSAdapterTest, shouldReleaseDeviceWhenDestroyed)
{
    const CFakeSerialDevice device;
    const int iNextDescriptor = GetNextDescriptor();
    std::unique_ptr<ILightController> pController = std::make_unique<CLCP24100SSAdapter>();
    ASSERT_TRUE(pController->Open(device.GetPortName(), 19200));

    pController.reset();

    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}
