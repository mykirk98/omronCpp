#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

/* @brief RS-232 control class for the LCP24100SS light controller */
class CLCP24100SS
{
public:
    /* @brief CLCP24100SS constructor */
    CLCP24100SS();
    /* @brief CLCP24100SS destructor */
    ~CLCP24100SS();

    /* @brief Open the port
    @param port Serial port name
    @param baud Baud rate (default: 19200) */
    bool Open(const std::string& port, unsigned long baud = 19200);
    /* @brief Close the serial port */
    void Close();
    /* @brief Whether the serial port is open */
    bool IsOpen() const;
    /* @brief Set the brightness
    @param channel Channel ('1'~'6')
    @param data Brightness value (0~240) */
    bool SetBrightness(char channel, int data);
    /* @brief Set the strobe time
    @param channel Channel ('1'~'6')
    @param data Strobe time (0.00~9.99ms) */
    bool SetStrobeTimeMs(char channel, double data);
    /* @brief Trigger the light
    @param channel Channel ('1'~'6') */
    bool Trigger(char channel);

private:
#ifdef _WIN32
    void* m_hSerial; // HANDLE
#else
    int m_iFd; // file descriptor
#endif // _WIN32
    bool m_bOpen;
    /* @brief Write to the serial port repeatedly until all the data is written
    @param buffer Data buffer to write
    @param len Buffer length in bytes */
    bool WriteAll(const void* buffer, unsigned long len);
    /* @brief Write to the serial port repeatedly until the string data is written
    @param bytes String data to write */
    bool WriteAll(const std::string& bytes);
    /* @brief Build an 8-byte frame
    @param ch Channel ('1'~'6')
    @param mode1 Command mode 1 ('P': brightness, 'T': strobe time, 'F': trigger)
    @param data3 Data (0~999)	*/
    std::string MakeFrame(char ch, char mode1, int data3) const;

#ifndef _WIN32
    /* @brief Configure POSIX termios
    @param baud Baud rate */
    bool SetupTermios(unsigned long baud);
#endif
};
