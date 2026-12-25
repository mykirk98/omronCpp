#pragma once

#include "ILightController.h"
#include "LCP100DC.h"

/* @brief Adapter class for CLCP100DC */
class CLCP100DCAdapter : public ILightController
{
public:
    /* @brief CLCP100DCAdapter constructor */
    explicit CLCP100DCAdapter(bool lowercase = false)
        : m_pImplementation(std::make_unique<CLCP100DC>(lowercase))
    {
    }
    /* @brief CLCP100DCAdapter destructor */
    ~CLCP100DCAdapter() override
    {
        Close();
    }
    /* @brief Open the serial port
    @param port Serial port name
    @param baud Baud rate (default: 19200) */
    bool Open(const std::string& port, unsigned long baud = 19200) override
    {
        return m_pImplementation->Open(port, baud);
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
    @param channel Channel ('1'~'2', 'Z'/'z': all)
    @param value Brightness value (0~100) */
    bool SetBrightness(char channel, int value) override
    {
        return m_pImplementation->SetBrightness(channel, value);
    }
    /* @brief Trigger the light
    @param channel Channel ('1'~'2', 'Z'/'z': all)
    @param ms Wait time in milliseconds */
    bool TriggerMs(char channel, double ms) override
    {
        return m_pImplementation->TriggerMs(channel, ms);
    }

protected:
private:
    /* @brief The actual CLCP100DC implementation */
    std::unique_ptr<CLCP100DC> m_pImplementation;
};