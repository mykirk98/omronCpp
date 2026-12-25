#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#endif

/* @brief RS-232 control class for the LCP100DC light controller */
class CLCP100DC
{
public:
    /* @brief CLCP100DC constructor */
    explicit CLCP100DC(bool bUseLowercase = false);
    /* @brief CLCP100DC destructor */
    ~CLCP100DC();

    CLCP100DC(const CLCP100DC&) = delete;
    CLCP100DC& operator=(const CLCP100DC&) = delete;
    CLCP100DC(CLCP100DC&&) = delete;
    CLCP100DC& operator=(CLCP100DC&&) = delete;

    /* @brief Open the serial port
    @param sPort Serial port name
    @param ulBaud Baud rate (default: 19200) */
    bool Open(const std::string& sPort, unsigned long ulBaud = 19200);
    /* @brief Close the serial port */
    void Close();
    /* @brief Whether the serial port is open */
    bool IsOpen() const;
    /* @brief Switch between lowercase and uppercase commands */
    void SetUseLowercase(bool bUseLowercase)
    {
        m_bLowercase = bUseLowercase;
    }
    /* @brief Set the brightness
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param iData Brightness value (0~100) */
    bool SetBrightness(char cChannel, int iData);

    /* @brief Turn the light on
    @param cChannel Channel ('1'~'2', 'Z'/'z': all) */
    bool TurnOn(char cChannel);
    /* @brief Turn the light off
    @param cChannel Channel ('1'~'2', 'Z'/'z': all) */
    bool TurnOff(char cChannel);
    /* @brief Turn the light on, wait (ms), then turn it off */
    bool TriggerMs(char cChannel, double ms);

private:
#ifdef _WIN32
    void* m_hSerial; // HANDLE
#else
    int m_iFd; // file descriptor
#endif
    bool m_bOpen;
    bool m_bLowercase;

    /* @brief Write to the serial port repeatedly until all the data is written
    @param pBuffer Data buffer to write
    @param ulLen Buffer length in bytes */
    bool WriteAll(const void* pBuffer, unsigned long ulLen);
    /* @brief Write to the serial port repeatedly until the string data is written
    @param sBytes String data to write */
    bool WriteAll(const std::string& sBytes);
    /* @brief Build an 8-byte frame (STX CH CMD DATA(4) ETX)
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param cCmd Command character ('D'/'d': set brightness)
    @param iData Data (0~100) */
    std::string MakeFrame8(char cChannel, char cCmd, int iData) const;
    /* @brief Build a 4-byte frame (STX CH CMD ETX)
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param cCmd Command character ('O'/'o': ON, 'F'/'f': OFF) */
    std::string MakeFrame4(char cChannel, char cCmd) const;
#ifndef _WIN32
    /* @brief Configure POSIX termios
    @param ulBaud Baud rate */
    bool SetupTermios(unsigned long ulBaud);
#endif

    static inline char PickCase(char cUpper, char cLower, bool bUseLower)
    {
        return bUseLower ? cLower : cUpper;
    }
};
