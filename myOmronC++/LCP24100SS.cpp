#include "LCP24100SS.h"

#include <cmath>
#include <cstdio>
#include <string>

bool CLCP24100SS::Open(const std::string& sPort, unsigned long ulBaud)
{
    return m_port.Open(sPort, ulBaud);
}

void CLCP24100SS::Close()
{
    m_port.Close();
}

bool CLCP24100SS::IsOpen() const
{
    return m_port.IsOpen();
}

std::string CLCP24100SS::MakeFrame(char cChannel, char cMode1, int iData3) const
{
    // Channels are '1'~'6'
    if (cChannel < '1' || cChannel > '6')
        cChannel = '1';
    if (iData3 < 0)
    {
        iData3 = 0;
    }
    if (iData3 > 999)
    {
        iData3 = 999;
    }

    char szData3[4];
    std::snprintf(szData3, sizeof(szData3), "%03d", iData3);

    std::string sFrame;
    sFrame.push_back('\x02');   // STX
    sFrame.push_back(cChannel); // CH
    sFrame.push_back(cMode1);   // MODE1 (P, T, F)
    sFrame.append(szData3, 3);  // DATA3 "000"~"999"
    sFrame.push_back('R');      // Mode2 (always 'R')
    sFrame.push_back('\x03');   // ETX
    return sFrame;
}

bool CLCP24100SS::SetBrightness(char cChannel, int iData)
{
    if (iData < 0)
    {
        iData = 0;
    }
    if (iData > 240)
    {
        iData = 240;
    }

    std::string sFrame = MakeFrame(cChannel, 'P', iData);

    return m_port.Write(sFrame);
}

bool CLCP24100SS::SetStrobeTimeMs(char cChannel, double data)
{
    if (data < 0.0)
    {
        data = 0.0;
    }
    if (data > 9.99)
    {
        data = 9.99;
    }

    int iTicks = static_cast<int>(std::lround(data * 100.0)); // units of 0.01 ms -> 0~999

    std::string sFrame = MakeFrame(cChannel, 'T', iTicks);
    return m_port.Write(sFrame);
}

bool CLCP24100SS::Trigger(char cChannel)
{
    std::string sFrame = MakeFrame(cChannel, 'F', 0);
    return m_port.Write(sFrame);
}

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
