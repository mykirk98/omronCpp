#include "LCP100DC.h"

CLCP100DC::CLCP100DC(bool bUseLowercase)
#ifdef _WIN32
    : m_hSerial(INVALID_HANDLE_VALUE),
      m_bOpen(false),
      m_bLowercase(bUseLowercase)
#else
    : m_iFd(-1),
      m_bOpen(false),
      m_bLowercase(bUseLowercase)
#endif
{
}

CLCP100DC::~CLCP100DC()
{
    Close();
}

bool CLCP100DC::IsOpen() const
{
    return m_bOpen;
}

bool CLCP100DC::Open(const std::string& sPort, unsigned long ulBaud)
{
    Close();
#ifdef _WIN32
    std::wstring wport(sPort.begin(), sPort.end());
    if (wport.rfind(L"\\\\.\\", 0) != 0)
    {
        if (wport.rfind(L"COM", 0) == 0)
            wport = L"\\\\.\\" + wport;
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
    dcb.BaudRate = ulBaud;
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
    m_iFd = ::open(sPort.c_str(), O_RDWR | O_NOCTTY);
    if (m_iFd < 0)
    {
        return false;
    }
    if (!SetupTermios(ulBaud))
    {
        ::close(m_iFd);
        m_iFd = -1;

        return false;
    }
#endif
    m_bOpen = true;

    return true;
}

void CLCP100DC::Close()
{
    if (!m_bOpen)
    {
        return;
    }

#ifdef _WIN32
    CloseHandle(m_hSerial);
    m_hSerial = INVALID_HANDLE_VALUE;
#else
    ::close(m_iFd);
    m_iFd = -1;
#endif
    m_bOpen = false;
}

bool CLCP100DC::WriteAll(const void* pBuffer, unsigned long ulLen)
{
    if (!m_bOpen)
    {
        return false;
    }

#ifdef _WIN32
    DWORD bytesWritten = 0;
    if (!WriteFile(m_hSerial, pBuffer, ulLen, &bytesWritten, nullptr))
    {
        return false;
    }
    return bytesWritten == ulLen;
#else
    ssize_t bytesWritten = ::write(m_iFd, pBuffer, ulLen);
    return (bytesWritten == static_cast<ssize_t>(ulLen));
#endif
}
bool CLCP100DC::WriteAll(const std::string& sBytes)
{
    return WriteAll(sBytes.data(), static_cast<unsigned long>(sBytes.size()));
}

std::string CLCP100DC::MakeFrame8(char cChannel, char cCmd, int iData) const
{
    // CH : '1'~'2', 'Z'/'z': all
    if (!((cChannel >= '1' && cChannel <= '2') || cChannel == 'Z' || cChannel == 'z'))
    {
        cChannel = '1';
    }

    if (iData < 0)
    {
        iData = 0;
    }
    if (iData > 100)
    {
        iData = 100;
    }

    char szData[5];
    std::snprintf(szData, sizeof(szData), "%04d", iData);
    std::string sFrame;
    sFrame.push_back('\x02');   // STX
    sFrame.push_back(cChannel); // CH
    sFrame.push_back(cCmd);     // CMD (D/d)
    sFrame.append(szData, 4);   // DATA "0000"~"0100"
    sFrame.push_back('\x03');   // ETX

    return sFrame;
}

std::string CLCP100DC::MakeFrame4(char cChannel, char cCmd) const
{
    if (!((cChannel >= '1' && cChannel <= '2') || cChannel == 'Z' || cChannel == 'z'))
    {
        cChannel = '1';
    }

    std::string sFrame;
    sFrame.push_back('\x02');   // STX
    sFrame.push_back(cChannel); // CH
    sFrame.push_back(cCmd);     // CMD (O/o, F/f)
    sFrame.push_back('\x03');   // ETX

    return sFrame;
}

bool CLCP100DC::SetBrightness(char cChannel, int iData)
{
    const char cCmd = PickCase('D', 'd', m_bLowercase);

    return WriteAll(MakeFrame8(cChannel, cCmd, iData));
}

bool CLCP100DC::TurnOn(char cChannel)
{
    const char cCmd = PickCase('O', 'o', m_bLowercase);

    return WriteAll(MakeFrame4(cChannel, cCmd));
}

bool CLCP100DC::TurnOff(char cChannel)
{
    const char cCmd = PickCase('F', 'f', m_bLowercase);

    return WriteAll(MakeFrame4(cChannel, cCmd));
}

bool CLCP100DC::TriggerMs(char cChannel, double ms)
{
    if (!TurnOn(cChannel))
    {
        return false;
    }

    if (ms > 0)
    {
        auto dur = std::chrono::duration<double, std::milli>(ms);
        std::this_thread::sleep_for(dur);
    }

    return TurnOff(cChannel);
}

#ifndef _WIN32
bool CLCP100DC::SetupTermios(unsigned long ulBaud)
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
    switch (ulBaud)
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

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 5;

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

// Example usage of CLCP100DC class
/*
    CLCP100DC ctrl;
    if (!ctrl.Open("/dev/ttyUSB0", 19200)) // "COM5" on Windows
    {
        return 1;
    }
    ctrl.SetBrightness('1', 60); // 60% brightness
    ctrl.TriggerMs('1', 30.0);  // on for 30 ms
    ctrl.TurnOff('Z');           // all channels off
    ctrl.Close();
*/
