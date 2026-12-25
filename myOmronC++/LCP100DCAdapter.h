#pragma once

#include "ILightController.h"
#include "LCP100DC.h"

/* @brief Adapter class for LCP100DC */
class LCP100DCAdapter : public ILightController
{
public:
    /* @brief LCP100DCAdapter constructor */
    explicit LCP100DCAdapter(bool lowercase = false)
        : pImplementation(std::make_unique<LCP100DC>(lowercase))
    {
    }
    /* @brief LCP100DCAdapter destructor */
    ~LCP100DCAdapter() override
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
    @param channel Channel ('1'~'2', 'Z'/'z': all)
    @param value Brightness value (0~100) */
    bool setBrightness(char channel, int value) override
    {
        return pImplementation->setBrightness(channel, value);
    }
    /* @brief Trigger the light
    @param channel Channel ('1'~'2', 'Z'/'z': all)
    @param ms Wait time in milliseconds */
    bool trigger_ms(char channel, double ms) override
    {
        return pImplementation->trigger_ms(channel, ms);
    }

protected:
private:
    /* @brief The actual LCP100DC implementation */
    std::unique_ptr<LCP100DC> pImplementation;
};