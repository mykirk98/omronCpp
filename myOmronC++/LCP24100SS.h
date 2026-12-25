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
class LCP24100SS
{
public:
    /* @brief LCP24100SS constructor */
    LCP24100SS();
    /* @brief LCP24100SS destructor */
    ~LCP24100SS();

    /* @brief Open the port
    @param port Serial port name
    @param baud Baud rate (default: 19200) */
    bool open(const std::string& port, unsigned long baud = 19200);
    /* @brief Close the serial port */
    void close();
    /* @brief Whether the serial port is open */
    bool isOpen() const;
    /* @brief Set the brightness
    @param channel Channel ('1'~'6')
    @param data Brightness value (0~240) */
    bool setBrightness(char channel, int data);
    /* @brief Set the strobe time
    @param channel Channel ('1'~'6')
    @param data Strobe time (0.00~9.99ms) */
    bool setStrobeTime_ms(char channel, double data);
    /* @brief Trigger the light
    @param channel Channel ('1'~'6') */
    bool trigger(char channel);

private:
#ifdef _WIN32
    void* hSerial_; // HANDLE
#else
    int fd_; // file descriptor
#endif // _WIN32
    bool open_;
    /* @brief Write to the serial port repeatedly until all the data is written
    @param buffer Data buffer to write
    @param len Buffer length in bytes */
    bool writeAll(const void* buffer, unsigned long len);
    /* @brief Write to the serial port repeatedly until the string data is written
    @param bytes String data to write */
    bool writeAll(const std::string& bytes);
    /* @brief Build an 8-byte frame
    @param ch Channel ('1'~'6')
    @param mode1 Command mode 1 ('P': brightness, 'T': strobe time, 'F': trigger)
    @param data3 Data (0~999)	*/
    std::string makeFrame(char ch, char mode1, int data3) const;

#ifndef _WIN32
    /* @brief Configure POSIX termios
    @param baud Baud rate */
    bool setupTermios(unsigned long baud);
#endif
};
