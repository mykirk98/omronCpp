#include "SerialPort.h"

#include <termios.h>

#include <gtest/gtest.h>

#include "FakeSerialDevice.h"
#include "LCP100DC.h"
#include "LCP24100SS.h"

/**
 * @brief Behavior shared by every class that owns a serial port.
 */
template <typename Port>
class CSerialPortTest : public testing::Test
{
protected:
    CFakeSerialDevice m_device;
    Port m_port;
};

using PortOwners = testing::Types<CSerialPort, CLCP100DC, CLCP24100SS>;
TYPED_TEST_SUITE(CSerialPortTest, PortOwners);

TYPED_TEST(CSerialPortTest, shouldBeClosedBeforeOpen)
{
    EXPECT_FALSE(this->m_port.IsOpen());
}

TYPED_TEST(CSerialPortTest, shouldOpenDevice)
{
    EXPECT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));
    EXPECT_TRUE(this->m_port.IsOpen());
}

TYPED_TEST(CSerialPortTest, shouldFailToOpenMissingDevice)
{
    EXPECT_FALSE(this->m_port.Open("/dev/no-such-port", 19200));
    EXPECT_FALSE(this->m_port.IsOpen());
}

TYPED_TEST(CSerialPortTest, shouldSetEightDataBitsNoParityOneStopBit)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));

    const termios settings = this->m_device.GetLineSettings();
    EXPECT_EQ(settings.c_cflag & CSIZE, static_cast<tcflag_t>(CS8));
    EXPECT_EQ(settings.c_cflag & (PARENB | CSTOPB), 0U);
    EXPECT_EQ(settings.c_cflag & (CLOCAL | CREAD), static_cast<tcflag_t>(CLOCAL | CREAD));
}

TYPED_TEST(CSerialPortTest, shouldSendBytesUnchangedWithoutFlowControl)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));

    const termios settings = this->m_device.GetLineSettings();
    EXPECT_EQ(settings.c_oflag & OPOST, 0U);
    EXPECT_EQ(settings.c_lflag & (ICANON | ECHO | ISIG), 0U);
    EXPECT_EQ(settings.c_iflag & (IXON | IXOFF | IXANY), 0U);
    EXPECT_EQ(settings.c_cflag & CRTSCTS, 0U);
}

TYPED_TEST(CSerialPortTest, shouldReturnFromReadsAfterHalfASecond)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));

    const termios settings = this->m_device.GetLineSettings();
    EXPECT_EQ(settings.c_cc[VMIN], 0);
    EXPECT_EQ(settings.c_cc[VTIME], 5);
}

TYPED_TEST(CSerialPortTest, shouldUseRequestedSpeed)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 9600));

    const termios settings = this->m_device.GetLineSettings();
    EXPECT_EQ(cfgetospeed(&settings), static_cast<speed_t>(B9600));
    EXPECT_EQ(cfgetispeed(&settings), static_cast<speed_t>(B9600));
}

TYPED_TEST(CSerialPortTest, shouldUse19200ForUnsupportedSpeed)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 115200));

    const termios settings = this->m_device.GetLineSettings();
    EXPECT_EQ(cfgetospeed(&settings), static_cast<speed_t>(B19200));
}

TYPED_TEST(CSerialPortTest, shouldDropDataLeftFromBeforeOpening)
{
    this->m_device.SendLine("leftover");
    ASSERT_GT(this->m_device.GetUnreadSize(), 0);

    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));

    EXPECT_EQ(this->m_device.GetUnreadSize(), 0);
}

TYPED_TEST(CSerialPortTest, shouldReleaseDeviceWhenClosed)
{
    const int iNextDescriptor = GetNextDescriptor();
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));
    ASSERT_NE(GetNextDescriptor(), iNextDescriptor);

    this->m_port.Close();

    EXPECT_FALSE(this->m_port.IsOpen());
    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}

TYPED_TEST(CSerialPortTest, shouldReleaseDeviceWhenReopened)
{
    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));
    const int iNextDescriptor = GetNextDescriptor();

    ASSERT_TRUE(this->m_port.Open(this->m_device.GetPortName(), 19200));

    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}

TYPED_TEST(CSerialPortTest, shouldReleaseDeviceWhenSetupFails)
{
    const int iNextDescriptor = GetNextDescriptor();

    // `/dev/null` opens like a port but has no line settings, so the setup after opening fails.
    EXPECT_FALSE(this->m_port.Open("/dev/null", 19200));

    EXPECT_FALSE(this->m_port.IsOpen());
    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}

TYPED_TEST(CSerialPortTest, shouldReleaseDeviceWhenDestroyed)
{
    const int iNextDescriptor = GetNextDescriptor();
    {
        TypeParam port;
        ASSERT_TRUE(port.Open(this->m_device.GetPortName(), 19200));
    }
    EXPECT_EQ(GetNextDescriptor(), iNextDescriptor);
}
