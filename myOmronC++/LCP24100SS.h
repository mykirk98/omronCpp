#pragma once

#include <string>

#include "SerialPort.h"

/* @brief RS-232 control class for the LCP24100SS light controller */
class CLCP24100SS
{
public:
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
    CSerialPort m_port;

    /* @brief Build an 8-byte frame
    @param cChannel Channel ('1'~'6')
    @param cMode1 Command mode 1 ('P': brightness, 'T': strobe time, 'F': trigger)
    @param iData3 Data (0~999)	*/
    std::string MakeFrame(char cChannel, char cMode1, int iData3) const;
};
