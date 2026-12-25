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
    explicit CLCP100DC(bool useLowercase = false);
    /* @brief CLCP100DC destructor */
    ~CLCP100DC();

    /* @brief Open the serial port
    @param port Serial port name
    @param baud Baud rate (default: 19200) */
    bool Open(const std::string& port, unsigned long baud = 19200);
    /* @brief Close the serial port */
    void Close();
    /* @brief Whether the serial port is open */
    bool IsOpen() const;
    /* @brief Switch between lowercase and uppercase commands */
    void SetUseLowercase(bool v)
    {
        m_bLowercase = v;
    }
    /* @brief Set the brightness
    @param channel Channel ('1'~'2', 'Z'/'z': all)
    @param data Brightness value (0~100) */
    bool SetBrightness(char channel, int data);

    /* @brief Turn the light on
    @param channel Channel ('1'~'2', 'Z'/'z': all) */
    bool TurnOn(char channel);
    /* @brief Turn the light off
    @param channel Channel ('1'~'2', 'Z'/'z': all) */
    bool TurnOff(char channel);
    /* @brief Turn the light on, wait (ms), then turn it off */
    bool TriggerMs(char channel, double ms);

private:
#ifdef _WIN32
    void* m_hSerial; // HANDLE
#else
    int m_iFd; // file descriptor
#endif
    bool m_bOpen;
    bool m_bLowercase;

    /* @brief Write to the serial port repeatedly until all the data is written
    @param buffer Data buffer to write
    @param len Buffer length in bytes */
    bool WriteAll(const void* buffer, unsigned long len);
    /* @brief Write to the serial port repeatedly until the string data is written
    @param bytes String data to write */
    bool WriteAll(const std::string& bytes);
    /* @brief Build an 8-byte frame (STX CH CMD DATA(4) ETX)
    @param ch Channel ('1'~'2', 'Z'/'z': all)
    @param cmd Command character ('D'/'d': set brightness)
    @param data Data (0~100) */
    std::string MakeFrame8(char ch, char cmd, int data) const;
    /* @brief Build a 4-byte frame (STX CH CMD ETX)
    @param ch Channel ('1'~'2', 'Z'/'z': all)
    @param cmd Command character ('O'/'o': ON, 'F'/'f': OFF) */
    std::string MakeFrame4(char ch, char cmd) const;
#ifndef _WIN32
    /* @brief Configure POSIX termios
    @param baud Baud rate */
    bool SetupTermios(unsigned long baud);
#endif

    static inline char PickCase(char upper, char lower, bool useLower)
    {
        return useLower ? lower : upper;
    }
};
