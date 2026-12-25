#pragma once

#include <string>

#include <termios.h>

/**
 * @brief Serial device simulated with a pseudo terminal. Its line starts with settings that do not suit the light controllers, so a test sees which ones the code under test applies.
 */
class CFakeSerialDevice final
{
public:
    CFakeSerialDevice();
    ~CFakeSerialDevice();

    CFakeSerialDevice(const CFakeSerialDevice&) = delete;
    CFakeSerialDevice& operator=(const CFakeSerialDevice&) = delete;
    CFakeSerialDevice(CFakeSerialDevice&&) = delete;
    CFakeSerialDevice& operator=(CFakeSerialDevice&&) = delete;

    /**
     * @brief Get the port that leads to this device.
     * @return Name to open in place of a real serial port
     */
    const std::string& GetPortName() const noexcept;

    /**
     * @brief Get the line settings that the code under test applied to the port.
     * @return Speed, framing and flow control of the line
     */
    termios GetLineSettings() const;

    /**
     * @brief Read what the device received, waiting until enough frames have arrived.
     * @param iCount Number of frames to wait for
     * @return Every byte received since the last read, even when it is more or less than the frames asked for
     */
    std::string ReadFrames(int iCount) const;

    /**
     * @brief Send a line of text to the port and wait until it has arrived.
     * @param sText Text without a line break
     */
    void SendLine(const std::string& sText) const;

    /**
     * @brief Get how much of what the device sent is still waiting at the port.
     * @return Number of unread bytes
     */
    int GetUnreadSize() const;

private:
    int m_iDeviceFd; // the device's end of the line
    int m_iLineFd;   // keeps the port's end alive, so its settings survive between openings
    std::string m_sPortName;
};

/**
 * @brief Wrap a payload the way the light controllers expect it.
 * @param sPayload Characters between the start and the end marker
 * @return The complete frame
 */
std::string Frame(const std::string& sPayload);

/**
 * @brief Get the descriptor that the next opened file would receive. It rises while something is held open.
 * @return Lowest free file descriptor of this process
 */
int GetNextDescriptor();
