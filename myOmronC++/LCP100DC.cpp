#include "LCP100DC.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

CLCP100DC::CLCP100DC(bool bUseLowercase)
    : m_bLowercase(bUseLowercase)
{
}

bool CLCP100DC::Open(const std::string& sPort, unsigned long ulBaud)
{
    return m_port.Open(sPort, ulBaud);
}

void CLCP100DC::Close()
{
    m_port.Close();
}

bool CLCP100DC::IsOpen() const
{
    return m_port.IsOpen();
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

    return m_port.Write(MakeFrame8(cChannel, cCmd, iData));
}

bool CLCP100DC::TurnOn(char cChannel)
{
    const char cCmd = PickCase('O', 'o', m_bLowercase);

    return m_port.Write(MakeFrame4(cChannel, cCmd));
}

bool CLCP100DC::TurnOff(char cChannel)
{
    const char cCmd = PickCase('F', 'f', m_bLowercase);

    return m_port.Write(MakeFrame4(cChannel, cCmd));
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
