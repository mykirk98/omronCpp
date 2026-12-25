#pragma once

#include <string>

#include "SerialPort.h"

/* @brief RS-232 control class for the LCP100DC light controller */
class CLCP100DC
{
public:
    /* @brief CLCP100DC constructor */
    explicit CLCP100DC(bool bUseLowercase = false);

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
    CSerialPort m_port;
    bool m_bLowercase;

    /* @brief Build an 8-byte frame (STX CH CMD DATA(4) ETX)
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param cCmd Command character ('D'/'d': set brightness)
    @param iData Data (0~100) */
    std::string MakeFrame8(char cChannel, char cCmd, int iData) const;
    /* @brief Build a 4-byte frame (STX CH CMD ETX)
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param cCmd Command character ('O'/'o': ON, 'F'/'f': OFF) */
    std::string MakeFrame4(char cChannel, char cCmd) const;

    static inline char PickCase(char cUpper, char cLower, bool bUseLower)
    {
        return bUseLower ? cLower : cUpper;
    }
};
