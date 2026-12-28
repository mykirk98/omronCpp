#pragma once

#include <expected>
#include <string>

/**
 * @brief The light that shines on the part while an image is captured.
 */
class ILight
{
public:
    virtual ~ILight() = default;

    ILight(const ILight&) = delete;
    ILight& operator=(const ILight&) = delete;
    ILight(ILight&&) = delete;
    ILight& operator=(ILight&&) = delete;

    /**
     * @brief Turn the light on.
     * @return Nothing, or the cause for the log when it cannot be turned on.
     */
    [[nodiscard]] virtual std::expected<void, std::string> TurnOn() = 0;

    /**
     * @brief Turn the light off.
     * @return Nothing, or the cause for the log when it cannot be turned off.
     */
    [[nodiscard]] virtual std::expected<void, std::string> TurnOff() = 0;

protected:
    ILight() = default;
};
