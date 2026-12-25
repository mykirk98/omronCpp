#include "LCP24100SS.h"

LCP24100SS::LCP24100SS()
#ifdef _WIN32
    : hSerial_(INVALID_HANDLE_VALUE),
      open_(false)
#else
    : fd_(-1),
      open_(false)
#endif
{
}

LCP24100SS::~LCP24100SS()
{
    close();
}

bool LCP24100SS::isOpen() const
{
    return open_;
}

bool LCP24100SS::open(const std::string& port, unsigned long baud)
{
    close();

#ifdef _WIN32
    std::wstring wport(port.begin(), port.end());
    if (wport.rfind(L"\\\\.\\", 0) != 0)
    {
        if (wport.rfind(L"COM", 0) == 0)
        {
            wport = L"\\\\.\\" + wport;
        }
    }
    hSerial_ = CreateFileW(wport.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hSerial_ == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DCB dcb = {0}; // Device Control Block
    dcb.DCBlength = sizeof(DCB);
    if (!GetCommState(hSerial_, &dcb))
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

    if (!SetCommState(hSerial_, &dcb))
    {
        return false;
    }

    COMMTIMEOUTS timeouts = {0};
    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutConstant = 50;
    timeouts.ReadTotalTimeoutMultiplier = 10;
    timeouts.WriteTotalTimeoutConstant = 50;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(hSerial_, &timeouts);

#else
    fd_ = ::open(port.c_str(), O_RDWR | O_NOCTTY | O_SYNC);
    if (fd_ < 0)
    {
        return false;
    }
    if (!setupTermios(baud))
    {
        return false;
    }
#endif

    open_ = true;

    return true;
}

void LCP24100SS::close()
{
    if (!open_)
        return;

#ifdef _WIN32
    CloseHandle(hSerial_);
    hSerial_ = INVALID_HANDLE_VALUE;
#else
    ::close(fd_);
    fd_ = -1;
#endif
    open_ = false;
}

bool LCP24100SS::writeAll(const void* buffer, unsigned long len)
{
    if (!open_)
        return false;

#ifdef _WIN32
    DWORD bytes_written = 0;
    if (!WriteFile(hSerial_, buffer, len, &bytes_written, nullptr))
        return false;

    return bytes_written == len;
#else
    ssize_t bytes_written = ::write(fd_, buffer, len);

    return (bytes_written == (ssize_t)len);
#endif
}

bool LCP24100SS::writeAll(const std::string& bytes)
{
    return writeAll(bytes.data(), (unsigned long)bytes.size());
}

std::string LCP24100SS::makeFrame(char ch, char mode1, int data3) const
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

bool LCP24100SS::setBrightness(char channel, int data)
{
    if (data < 0)
    {
        data = 0;
    }
    if (data > 240)
    {
        data = 240;
    }

    std::string frame = makeFrame(channel, 'P', data);

    return writeAll(frame);
}

bool LCP24100SS::setStrobeTime_ms(char channel, double data)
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

    std::string frame = makeFrame(channel, 'T', ticks);
    return writeAll(frame);
}

bool LCP24100SS::trigger(char channel)
{
    std::string frame = makeFrame(channel, 'F', 0);
    return writeAll(frame);
}

#ifndef _WIN32
bool LCP24100SS::setupTermios(unsigned long baud)
{
    struct termios tty;
    memset(&tty, 0, sizeof tty);

    if (tcgetattr(fd_, &tty) != 0)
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
    if (tcsetattr(fd_, TCSANOW, &tty) != 0)
    {
        return false;
    }

    // 7) Flush the buffers (drop leftover data right after opening)
    tcflush(fd_, TCIOFLUSH);

    return true;
}
#endif

/*
#include "LCP24100SS.h"
#include <iostream>

int main() {
    LCP24100SS ctrl;
#ifdef _WIN32
    if (!ctrl.open("COM3", 19200))
    {
        std::cerr << "open fail\n";
        return 1;
    }
#else
    if (!ctrl.open("/dev/ttyUSB0", 19200))
    {
        std::cerr << "open fail\n";
        return 1;
    }
#endif

    ctrl.setBrightness('1', 120);
    ctrl.setStrobeTime_ms('1', 2.00);
    ctrl.trigger('1');

    ctrl.close();
    return 0;
}
*/