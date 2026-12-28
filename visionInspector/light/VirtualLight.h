#pragma once

#include <expected>
#include <string>

#include "ILight.h"

/**
 * @brief A light that only remembers whether it is on. It sends nothing to any device.
 */
class CVirtualLight final : public ILight
{
public:
    /** @brief Always works, also when the light is on already. */
    [[nodiscard]] std::expected<void, std::string> TurnOn() noexcept override;

    /** @brief Always works, also when the light is off already. */
    [[nodiscard]] std::expected<void, std::string> TurnOff() noexcept override;

    /** @brief Tell whether the light is on. */
    [[nodiscard]] bool IsOn() const noexcept;

private:
    bool m_bOn = false;
};
