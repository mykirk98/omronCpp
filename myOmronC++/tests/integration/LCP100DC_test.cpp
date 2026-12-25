#include "LCP100DC.h"

#include <chrono>

#include <gtest/gtest.h>

#include "FakeSerialDevice.h"

/**
 * @brief Fixture with a controller connected to a simulated device.
 */
class CLCP100DCTest : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_controller.Open(m_device.GetPortName()));
    }

    CFakeSerialDevice m_device;
    CLCP100DC m_controller;
};

TEST_F(CLCP100DCTest, shouldSendBrightness)
{
    EXPECT_TRUE(m_controller.SetBrightness('1', 60));
    EXPECT_EQ(m_device.ReadFrames(1), Frame("1D0060"));
}

TEST_F(CLCP100DCTest, shouldLimitBrightnessToValidRange)
{
    EXPECT_TRUE(m_controller.SetBrightness('2', -1));
    EXPECT_TRUE(m_controller.SetBrightness('2', 101));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("2D0000") + Frame("2D0100"));
}

TEST_F(CLCP100DCTest, shouldAddressAllChannels)
{
    EXPECT_TRUE(m_controller.SetBrightness('Z', 60));
    EXPECT_TRUE(m_controller.SetBrightness('z', 60));
    EXPECT_TRUE(m_controller.TurnOff('Z'));
    EXPECT_TRUE(m_controller.TurnOff('z'));
    EXPECT_EQ(m_device.ReadFrames(4), Frame("ZD0060") + Frame("zD0060") + Frame("ZF") + Frame("zF"));
}

TEST_F(CLCP100DCTest, shouldUseFirstChannelForUnknownChannel)
{
    EXPECT_TRUE(m_controller.SetBrightness('3', 60));
    EXPECT_TRUE(m_controller.TurnOn('3'));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("1D0060") + Frame("1O"));
}

TEST_F(CLCP100DCTest, shouldSendLowercaseCommands)
{
    m_controller.SetUseLowercase(true);

    EXPECT_TRUE(m_controller.SetBrightness('1', 60));
    EXPECT_TRUE(m_controller.TurnOn('1'));
    EXPECT_TRUE(m_controller.TurnOff('1'));
    EXPECT_EQ(m_device.ReadFrames(3), Frame("1d0060") + Frame("1o") + Frame("1f"));
}

TEST_F(CLCP100DCTest, shouldKeepLightOnForGivenTimeWhenTriggered)
{
    const auto start = std::chrono::steady_clock::now();

    EXPECT_TRUE(m_controller.TriggerMs('1', 20.0));

    EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(20));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("1O") + Frame("1F"));
}

TEST_F(CLCP100DCTest, shouldRejectCommandsWhileClosed)
{
    m_controller.Close();

    EXPECT_FALSE(m_controller.SetBrightness('1', 60));
    EXPECT_FALSE(m_controller.TurnOn('1'));
    EXPECT_FALSE(m_controller.TurnOff('1'));
    EXPECT_FALSE(m_controller.TriggerMs('1', 1.0));
}
