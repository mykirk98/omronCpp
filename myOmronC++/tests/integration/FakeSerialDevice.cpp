#include "FakeSerialDevice.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static constexpr char START_OF_FRAME = '\x02';
static constexpr char END_OF_FRAME = '\x03';
static constexpr int ARRIVAL_TIMEOUT_MS = 1000;

/**
 * @brief Fail the test run when the operating system refuses a call.
 * @param bSucceeded Whether the call succeeded
 * @throws std::system_error when it did not
 */
static void Require(bool bSucceeded)
{
    if (!bSucceeded)
    {
        throw std::system_error(errno, std::generic_category(), "cannot simulate a serial device");
    }
}

CFakeSerialDevice::CFakeSerialDevice()
    : m_iDeviceFd(::posix_openpt(O_RDWR | O_NOCTTY)),
      m_iLineFd(-1)
{
    Require(m_iDeviceFd >= 0 && ::grantpt(m_iDeviceFd) == 0 && ::unlockpt(m_iDeviceFd) == 0);
    m_sPortName = ::ptsname(m_iDeviceFd);
    m_iLineFd = ::open(m_sPortName.c_str(), O_RDWR | O_NOCTTY);
    Require(m_iLineFd >= 0);

    termios settings = GetLineSettings();
    settings.c_iflag |= IXON | IXOFF | IXANY;
    settings.c_oflag |= OPOST;
    settings.c_lflag |= ICANON | ECHO | ISIG;
    settings.c_cflag &= ~(CSIZE | CLOCAL | CREAD);
    settings.c_cflag |= CS7 | PARENB | CSTOPB | CRTSCTS;
    settings.c_cc[VMIN] = 1;
    settings.c_cc[VTIME] = 0;
    ::cfsetospeed(&settings, B300);
    ::cfsetispeed(&settings, B300);
    Require(::tcsetattr(m_iLineFd, TCSANOW, &settings) == 0);
}

CFakeSerialDevice::~CFakeSerialDevice()
{
    ::close(m_iLineFd);
    ::close(m_iDeviceFd);
}

const std::string& CFakeSerialDevice::GetPortName() const noexcept
{
    return m_sPortName;
}

termios CFakeSerialDevice::GetLineSettings() const
{
    termios settings{};
    Require(::tcgetattr(m_iLineFd, &settings) == 0);
    return settings;
}

std::string CFakeSerialDevice::ReadFrames(int iCount) const
{
    std::string sReceived;
    pollfd device{.fd = m_iDeviceFd, .events = POLLIN, .revents = 0};
    const auto isComplete = [&] { return std::ranges::count(sReceived, END_OF_FRAME) >= iCount; };
    while (::poll(&device, 1, isComplete() ? 0 : ARRIVAL_TIMEOUT_MS) > 0)
    {
        std::array<char, 256> buffer{};
        const ssize_t size = ::read(m_iDeviceFd, buffer.data(), buffer.size());
        if (size <= 0)
        {
            break;
        }
        sReceived.append(buffer.data(), static_cast<size_t>(size));
    }
    return sReceived;
}

void CFakeSerialDevice::SendLine(const std::string& sText) const
{
    const std::string sLine = sText + '\n';
    Require(::write(m_iDeviceFd, sLine.data(), sLine.size()) == static_cast<ssize_t>(sLine.size()));
    pollfd line{.fd = m_iLineFd, .events = POLLIN, .revents = 0};
    Require(::poll(&line, 1, ARRIVAL_TIMEOUT_MS) > 0);
}

int CFakeSerialDevice::GetUnreadSize() const
{
    int iSize = 0;
    Require(::ioctl(m_iLineFd, FIONREAD, &iSize) == 0);
    return iSize;
}

std::string Frame(const std::string& sPayload)
{
    return START_OF_FRAME + sPayload + END_OF_FRAME;
}

int GetNextDescriptor()
{
    const int iDescriptor = ::dup(STDERR_FILENO);
    ::close(iDescriptor);
    return iDescriptor;
}
