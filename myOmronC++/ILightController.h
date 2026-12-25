#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

/* @brief Common interface of light controllers */
class ILightController
{
public:
    /* @brief Virtual destructor */
    virtual ~ILightController() = default;

    /* @brief Open the serial port
    @param port Serial port name
    @param baud Baud rate */
    virtual bool open(const std::string& port, unsigned long baud) = 0;
    /* @brief Close the serial port */
    virtual void close() = 0;
    /* @brief Whether the serial port is open */
    virtual bool isOpen() const = 0;

    /* @brief Set the brightness
    @param channel Channel
    @param value Brightness value */
    virtual bool setBrightness(char channel, int value) = 0;

    /* @brief Trigger the light
    @param channel Channel
    @param ms Wait time in milliseconds */
    virtual bool trigger_ms(char channel, double ms) = 0;

protected:
private:
};