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

    CLCP24100SS(const CLCP24100SS&) = delete;
    CLCP24100SS& operator=(const CLCP24100SS&) = delete;
    CLCP24100SS(CLCP24100SS&&) = delete;
    CLCP24100SS& operator=(CLCP24100SS&&) = delete;

    /* @brief Open the port
    @param sPort Serial port name
    @param ulBaud Baud rate (default: 19200) */
    bool Open(const std::string& sPort, unsigned long ulBaud = 19200);
    /* @brief Close the serial port */
    void Close();
    /* @brief Whether the serial port is open */
    bool IsOpen() const;
    /* @brief Set the brightness
    @param cChannel Channel ('1'~'6')
    @param iData Brightness value (0~240) */
    bool SetBrightness(char cChannel, int iData);
    /* @brief Set the strobe time
    @param cChannel Channel ('1'~'6')
    @param data Strobe time (0.00~9.99ms) */
    bool SetStrobeTimeMs(char cChannel, double data);
    /* @brief Trigger the light
    @param cChannel Channel ('1'~'6') */
    bool Trigger(char cChannel);

private:
#ifdef _WIN32
    void* m_hSerial; // HANDLE
#else
    int m_iFd; // file descriptor
#endif // _WIN32
    bool m_bOpen;
    /* @brief Write to the serial port repeatedly until all the data is written
    @param pBuffer Data buffer to write
    @param ulLen Buffer length in bytes */
    bool WriteAll(const void* pBuffer, unsigned long ulLen);
    /* @brief Write to the serial port repeatedly until the string data is written
    @param sBytes String data to write */
    bool WriteAll(const std::string& sBytes);
    /* @brief Build an 8-byte frame
    @param cChannel Channel ('1'~'6')
    @param cMode1 Command mode 1 ('P': brightness, 'T': strobe time, 'F': trigger)
    @param iData3 Data (0~999)	*/
    std::string MakeFrame(char cChannel, char cMode1, int iData3) const;

#ifndef _WIN32
    /* @brief Configure POSIX termios
    @param ulBaud Baud rate */
    bool SetupTermios(unsigned long ulBaud);
#endif
};
