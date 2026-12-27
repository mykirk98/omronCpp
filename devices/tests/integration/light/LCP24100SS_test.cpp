#include "LCP24100SS.h"

#include <gtest/gtest.h>

#include "FakeSerialDevice.h"

/**
 * @brief Fixture with a controller connected to a simulated device.
 */
class CLCP24100SSTest : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_controller.Open(m_device.GetPortName()));
    }

    CFakeSerialDevice m_device;
    CLCP24100SS m_controller;
};

TEST_F(CLCP24100SSTest, shouldSendBrightness)
{
    EXPECT_TRUE(m_controller.SetBrightness('6', 60));
    EXPECT_EQ(m_device.ReadFrames(1), Frame("6P060R"));
}

TEST_F(CLCP24100SSTest, shouldLimitBrightnessToValidRange)
{
    EXPECT_TRUE(m_controller.SetBrightness('1', -1));
    EXPECT_TRUE(m_controller.SetBrightness('1', 241));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("1P000R") + Frame("1P240R"));
}

TEST_F(CLCP24100SSTest, shouldSendStrobeTimeInHundredthsOfMillisecond)
{
    EXPECT_TRUE(m_controller.SetStrobeTimeMs('1', 2.0));
    EXPECT_TRUE(m_controller.SetStrobeTimeMs('1', 0.29));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("1T200R") + Frame("1T029R"));
}

TEST_F(CLCP24100SSTest, shouldLimitStrobeTimeToValidRange)
{
    EXPECT_TRUE(m_controller.SetStrobeTimeMs('1', -0.01));
    EXPECT_TRUE(m_controller.SetStrobeTimeMs('1', 10.0));
    EXPECT_EQ(m_device.ReadFrames(2), Frame("1T000R") + Frame("1T999R"));
}

TEST_F(CLCP24100SSTest, shouldSendTrigger)
{
    EXPECT_TRUE(m_controller.Trigger('1'));
    EXPECT_EQ(m_device.ReadFrames(1), Frame("1F000R"));
}

TEST_F(CLCP24100SSTest, shouldUseFirstChannelForUnknownChannel)
{
    EXPECT_TRUE(m_controller.Trigger('7'));
    EXPECT_EQ(m_device.ReadFrames(1), Frame("1F000R"));
}

TEST_F(CLCP24100SSTest, shouldRejectCommandsWhileClosed)
{
    m_controller.Close();

    EXPECT_FALSE(m_controller.SetBrightness('1', 60));
    EXPECT_FALSE(m_controller.SetStrobeTimeMs('1', 2.0));
    EXPECT_FALSE(m_controller.Trigger('1'));
}
