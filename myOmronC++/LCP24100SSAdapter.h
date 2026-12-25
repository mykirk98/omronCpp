#pragma once

#include "ILightController.h"
#include "LCP24100SS.h"

/* @brief Adapter class for LCP24100SS */
class LCP24100SSAdapter : public ILightController
{
public:
    /* @brief LCP24100SSAdapter constructor */
    explicit LCP24100SSAdapter()
        : pImplementation(std::make_unique<LCP24100SS>())
    {
    }
    /* @brief LCP24100SSAdapter destructor */
    ~LCP24100SSAdapter() override
    {
        close();
    }
    /* @brief Open the serial port
    @param port Serial port name
    @param baud Baud rate (default: 19200) */
    bool open(const std::string& port, unsigned long baud = 19200) override
    {
        return pImplementation->open(port, baud);
    }
    /* @brief Close the serial port */
    void close() override
    {
        pImplementation->close();
    }
    /* @brief Whether the serial port is open */
    bool isOpen() const override
    {
        return pImplementation->isOpen();
    }
    /* @brief Set the brightness
    @param channel Channel ('1'~'6')
    @param value Brightness value (0~240) */
    bool setBrightness(char channel, int value) override
    {
        return pImplementation->setBrightness(channel, value);
    }
    /* @brief Trigger the light
    @param channel Channel ('1'~'6')
    @param ms Wait time in milliseconds */
    bool trigger_ms(char channel, double ms) override
    {
        if (!pImplementation->setStrobeTime_ms(channel, ms))
        {
            return false;
        }
        return pImplementation->trigger(channel);
    }

protected:
private:
    /* @brief The actual LCP24100SS implementation */
    std::unique_ptr<LCP24100SS> pImplementation;
};