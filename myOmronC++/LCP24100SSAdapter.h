#pragma once

#include "ILightController.h"
#include "LCP24100SS.h"

/* @brief Adapter class for CLCP24100SS */
class CLCP24100SSAdapter : public ILightController
{
public:
    /* @brief CLCP24100SSAdapter constructor */
    explicit CLCP24100SSAdapter()
        : m_pImplementation(std::make_unique<CLCP24100SS>())
    {
    }
    /* @brief CLCP24100SSAdapter destructor */
    ~CLCP24100SSAdapter() override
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
    @param channel Channel ('1'~'6')
    @param value Brightness value (0~240) */
    bool SetBrightness(char channel, int value) override
    {
        return m_pImplementation->SetBrightness(channel, value);
    }
    /* @brief Trigger the light
    @param channel Channel ('1'~'6')
    @param ms Wait time in milliseconds */
    bool TriggerMs(char channel, double ms) override
    {
        if (!m_pImplementation->SetStrobeTimeMs(channel, ms))
        {
            return false;
        }
        return m_pImplementation->Trigger(channel);
    }

protected:
private:
    /* @brief The actual CLCP24100SS implementation */
    std::unique_ptr<CLCP24100SS> m_pImplementation;
};