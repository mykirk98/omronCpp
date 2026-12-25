#include "SerialPort.h"

#include <optional>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>

static std::optional<HANDLE> OpenDevice(const std::string& sName)
{
    std::wstring path(sName.begin(), sName.end());
    // Windows finds COM10 and above only with this prefix.
    if (path.starts_with(L"COM"))
    {
        path = L"\\\\.\\" + path;
    }
    const HANDLE hDevice = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hDevice == INVALID_HANDLE_VALUE)
    {
        return std::nullopt;
    }
    return hDevice;
}

static bool ConfigureLine(HANDLE hDevice, unsigned long ulBaud)
{
    DCB dcb{}; // Device Control Block
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(hDevice, &dcb))
    {
        return false;
    }
    dcb.BaudRate = ulBaud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    // No flow control
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    if (!SetCommState(hDevice, &dcb))
    {
        return false;
    }

    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutConstant = 50;
    timeouts.ReadTotalTimeoutMultiplier = 10;
    timeouts.WriteTotalTimeoutConstant = 50;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(hDevice, &timeouts);
    return true;
}

static void CloseDevice(HANDLE hDevice) noexcept
{
    CloseHandle(hDevice);
}

static bool WriteToDevice(HANDLE hDevice, std::string_view bytes)
{
    DWORD written = 0;
    return WriteFile(hDevice, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
}

#else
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

static void CloseDevice(int iFd) noexcept
{
    ::close(iFd);
}

static bool WriteToDevice(int iFd, std::string_view bytes)
{
    return ::write(iFd, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size());
}
#endif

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
        CloseDevice(*m_handle);
        m_handle.reset();
    }
}

bool CSerialPort::IsOpen() const noexcept
{
    return m_handle.has_value();
}

bool CSerialPort::Write(std::string_view bytes)
{
    return m_handle && WriteToDevice(*m_handle, bytes);
}
