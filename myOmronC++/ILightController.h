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

    ILightController(const ILightController&) = delete;
    ILightController& operator=(const ILightController&) = delete;
    ILightController(ILightController&&) = delete;
    ILightController& operator=(ILightController&&) = delete;

    /* @brief Open the serial port
    @param sPort Serial port name
    @param ulBaud Baud rate */
    virtual bool Open(const std::string& sPort, unsigned long ulBaud) = 0;
    /* @brief Close the serial port */
    virtual void Close() = 0;
    /* @brief Whether the serial port is open */
    virtual bool IsOpen() const = 0;

    /* @brief Set the brightness
    @param cChannel Channel
    @param iValue Brightness value */
    virtual bool SetBrightness(char cChannel, int iValue) = 0;

    /* @brief Trigger the light
    @param cChannel Channel
    @param ms Wait time in milliseconds */
    virtual bool TriggerMs(char cChannel, double ms) = 0;

protected:
    ILightController() = default;

private:
};