#pragma once

#include "ILightController.h"
#include "LCP100DC.h"

/* @brief Adapter class for CLCP100DC */
class CLCP100DCAdapter : public ILightController
{
public:
    /* @brief CLCP100DCAdapter constructor */
    explicit CLCP100DCAdapter(bool bLowercase = false)
        : m_pImplementation(std::make_unique<CLCP100DC>(bLowercase))
    {
    }
    /* @brief CLCP100DCAdapter destructor */
    ~CLCP100DCAdapter() override
    {
        Close();
    }
    /* @brief Open the serial port
    @param sPort Serial port name
    @param ulBaud Baud rate (default: 19200) */
    bool Open(const std::string& sPort, unsigned long ulBaud = 19200) override
    {
        return m_pImplementation->Open(sPort, ulBaud);
    }
    /* @brief Close the serial port */
    void Close() override
    {
        m_pImplementation->Close();
    }
    /* @brief Whether the serial port is open */
    bool IsOpen() const override
    {
        return m_pImplementation->IsOpen();
    }

    /* @brief Set the brightness
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param iValue Brightness value (0~100) */
    bool SetBrightness(char cChannel, int iValue) override
    {
        return m_pImplementation->SetBrightness(cChannel, iValue);
    }
    /* @brief Trigger the light
    @param cChannel Channel ('1'~'2', 'Z'/'z': all)
    @param ms Wait time in milliseconds */
    bool TriggerMs(char cChannel, double ms) override
    {
        return m_pImplementation->TriggerMs(cChannel, ms);
    }

protected:
private:
    /* @brief The actual CLCP100DC implementation */
    std::unique_ptr<CLCP100DC> m_pImplementation;
};