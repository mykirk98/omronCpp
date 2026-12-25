#include "SerialPort.h"

#include <optional>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

static std::optional<int> OpenDevice(const std::string& sName)
{
    const int iFd = ::open(sName.c_str(), O_RDWR | O_NOCTTY);
    if (iFd < 0)
    {
        return std::nullopt;
    }
    return iFd;
}

static bool ConfigureLine(int iFd, unsigned long ulBaud)
{
    termios settings{};
    if (::tcgetattr(iFd, &settings) != 0)
    {
        return false;
    }

    ::cfmakeraw(&settings);
    const speed_t speed = ulBaud == 9600 ? B9600 : B19200;
    ::cfsetospeed(&settings, speed);
    ::cfsetispeed(&settings, speed);

    settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS); // no parity, 1 stop bit, no hardware flow control
    settings.c_cflag |= CS8 | CLOCAL | CREAD;                 // 8 data bits, ignore modem lines, enable the receiver
    settings.c_iflag &= ~(IXON | IXOFF | IXANY);              // no software flow control

    // A read returns after 0.5 seconds even when nothing arrives.
    settings.c_cc[VMIN] = 0;
    settings.c_cc[VTIME] = 5;

    if (::tcsetattr(iFd, TCSANOW, &settings) != 0)
    {
        return false;
    }

    // Drop data left over from before the port was opened.
    ::tcflush(iFd, TCIOFLUSH);
    return true;
}

CSerialPort::~CSerialPort()
{
    Close();
}

bool CSerialPort::Open(const std::string& sName, unsigned long ulBaud)
{
    Close();
    m_handle = OpenDevice(sName);
    if (m_handle && !ConfigureLine(*m_handle, ulBaud))
    {
        Close();
    }
    return IsOpen();
}

void CSerialPort::Close() noexcept
{
    if (m_handle)
    {
        ::close(*m_handle);
        m_handle.reset();
    }
}

bool CSerialPort::IsOpen() const noexcept
{
    return m_handle.has_value();
}

bool CSerialPort::Write(std::string_view bytes)
{
    return m_handle && ::write(*m_handle, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size());
}
