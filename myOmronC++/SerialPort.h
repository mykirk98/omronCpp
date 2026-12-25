#pragma once

#include <optional>
#include <string>
#include <string_view>

/**
 * @brief Serial line with 8 data bits, no parity, 1 stop bit and no flow control. It closes itself when destroyed.
 */
class CSerialPort final
{
public:
    CSerialPort() = default;
    ~CSerialPort();

    CSerialPort(const CSerialPort&) = delete;
    CSerialPort& operator=(const CSerialPort&) = delete;
    CSerialPort(CSerialPort&&) = delete;
    CSerialPort& operator=(CSerialPort&&) = delete;

    /**
     * @brief Open a port, closing the one that was open before.
     * @param sName System name of the port (e.g. `COM3`, `/dev/ttyUSB0`)
     * @param ulBaud Speed in baud; outside Windows, any value other than 9600 selects 19200
     */
    [[nodiscard]] bool Open(const std::string& sName, unsigned long ulBaud);

    /**
     * @brief Close the port if it is open.
     */
    void Close() noexcept;

    /**
     * @brief Tell whether a port is open.
     */
    bool IsOpen() const noexcept;

    /**
     * @brief Send bytes, which succeeds only if the port is open and accepts all of them at once.
     * @param bytes Bytes to send
     */
    [[nodiscard]] bool Write(std::string_view bytes);

private:
#ifdef _WIN32
    std::optional<void*> m_handle; // HANDLE
#else
    std::optional<int> m_handle; // file descriptor
#endif
};
