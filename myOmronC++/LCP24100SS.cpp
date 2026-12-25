#include "LCP24100SS.h"

CLCP24100SS::CLCP24100SS()
#ifdef _WIN32
    : m_hSerial(INVALID_HANDLE_VALUE),
      m_bOpen(false)
#else
    : m_iFd(-1),
      m_bOpen(false)
#endif
{
}

CLCP24100SS::~CLCP24100SS()
{
    Close();
}

bool CLCP24100SS::IsOpen() const
{
    return m_bOpen;
}

bool CLCP24100SS::Open(const std::string& port, unsigned long baud)
{
    Close();

#ifdef _WIN32
    std::wstring wport(port.begin(), port.end());
    if (wport.rfind(L"\\\\.\\", 0) != 0)
    {
        if (wport.rfind(L"COM", 0) == 0)
        {
            wport = L"\\\\.\\" + wport;
        }
    }
    m_hSerial = CreateFileW(wport.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (m_hSerial == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DCB dcb = {0}; // Device Control Block
    dcb.DCBlength = sizeof(DCB);
    if (!GetCommState(m_hSerial, &dcb))
    {
        return false;
    }
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    // No flow control
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fOutX = dcb.fInX = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;

    if (!SetCommState(m_hSerial, &dcb))
    {
        return false;
    }

    COMMTIMEOUTS timeouts = {0};
    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutConstant = 50;
    timeouts.ReadTotalTimeoutMultiplier = 10;
    timeouts.WriteTotalTimeoutConstant = 50;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(m_hSerial, &timeouts);

#else
    m_iFd = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_SYNC);
    if (m_iFd < 0)
    {
        return false;
    }
    if (!SetupTermios(baud))
    {
        return false;
    }
#endif

    m_bOpen = true;

    return true;
}

void CLCP24100SS::Close()
{
    if (!m_bOpen)
        return;

#ifdef _WIN32
    CloseHandle(m_hSerial);
    m_hSerial = INVALID_HANDLE_VALUE;
#else
    ::close(m_iFd);
    m_iFd = -1;
#endif
    m_bOpen = false;
}

bool CLCP24100SS::WriteAll(const void* buffer, unsigned long len)
{
    if (!m_bOpen)
        return false;

#ifdef _WIN32
    DWORD bytesWritten = 0;
    if (!WriteFile(m_hSerial, buffer, len, &bytesWritten, nullptr))
        return false;

    return bytesWritten == len;
#else
    ssize_t bytesWritten = ::write(m_iFd, buffer, len);

    return (bytesWritten == (ssize_t)len);
#endif
}

bool CLCP24100SS::WriteAll(const std::string& bytes)
{
    return WriteAll(bytes.data(), (unsigned long)bytes.size());
}

std::string CLCP24100SS::MakeFrame(char ch, char mode1, int data3) const
{
    // Channels are '1'~'6'
    if (ch < '1' || ch > '6')
        ch = '1';
    if (data3 < 0)
    {
        data3 = 0;
    }
    if (data3 > 999)
    {
        data3 = 999;
    }

    char d[4];
    std::snprintf(d, sizeof(d), "%03d", data3);

    std::string s;
    s.push_back('\x02'); // STX
    s.push_back(ch);     // CH
    s.push_back(mode1);  // MODE1 (P, T, F)
    s.append(d, 3);      // DATA3 "000"~"999"
    s.push_back('R');    // Mode2 (always 'R')
    s.push_back('\x03'); // ETX
    return s;
}

bool CLCP24100SS::SetBrightness(char channel, int data)
{
    if (data < 0)
    {
        data = 0;
    }
    if (data > 240)
    {
        data = 240;
    }

    std::string frame = MakeFrame(channel, 'P', data);

    return WriteAll(frame);
}

bool CLCP24100SS::SetStrobeTimeMs(char channel, double data)
{
    if (data < 0.0)
    {
        data = 0.0;
    }
    if (data > 9.99)
    {
        data = 9.99;
    }

    int ticks = (int)std::lround(data * 100.0); // units of 0.01 ms -> 0~999

    std::string frame = MakeFrame(channel, 'T', ticks);
    return WriteAll(frame);
}

bool CLCP24100SS::Trigger(char channel)
{
    std::string frame = MakeFrame(channel, 'F', 0);
    return WriteAll(frame);
}

#ifndef _WIN32
bool CLCP24100SS::SetupTermios(unsigned long baud)
{
    struct termios tty;
    memset(&tty, 0, sizeof tty);

    if (tcgetattr(m_iFd, &tty) != 0)
    {
        return false;
    }

    // 1) Initialize in fully raw mode
    cfmakeraw(&tty);

    // 2) Set the speed
    speed_t spd = B19200;
    switch (baud)
    {
    case 9600:
        spd = B9600;
        break;
    case 19200:
        spd = B19200;
        break;
    // Add other speeds if needed
    default:
        spd = B19200;
        break;
    }

    cfsetospeed(&tty, spd);
    cfsetispeed(&tty, spd);

    // 3) 8N1, enable local mode and the receiver
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;              // 8 data bits
    tty.c_cflag &= ~PARENB;          // no parity
    tty.c_cflag &= ~CSTOPB;          // 1 stop bit
    tty.c_cflag |= (CLOCAL | CREAD); // local & enable receiver

    // 4) Disable both hardware and software flow control
    tty.c_cflag &= ~CRTSCTS;                // HW flow off
    tty.c_iflag &= ~(IXON | IXOFF | IXANY); // SW flow off

    // 5) Read timeout (adjust if needed): non-blocking with a short timeout here
    tty.c_cc[VMIN] = 0;  // minimum number of bytes for read
    tty.c_cc[VTIME] = 5; // 0.5 seconds

    // 6) Apply immediately
    if (tcsetattr(m_iFd, TCSANOW, &tty) != 0)
    {
        return false;
    }

    // 7) Flush the buffers (drop leftover data right after opening)
    tcflush(m_iFd, TCIOFLUSH);

    return true;
}
#endif

// Example usage of CLCP24100SS class
/*
    CLCP24100SS ctrl;
    if (!ctrl.Open("/dev/ttyUSB0", 19200)) // "COM3" on Windows
    {
        return 1;
    }
    ctrl.SetBrightness('1', 120);
    ctrl.SetStrobeTimeMs('1', 2.00);
    ctrl.Trigger('1');
    ctrl.Close();
*/
