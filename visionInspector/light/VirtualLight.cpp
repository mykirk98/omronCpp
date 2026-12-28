#include "VirtualLight.h"

#include <expected>
#include <string>

std::expected<void, std::string> CVirtualLight::TurnOn() noexcept
{
    m_bOn = true;
    return {};
}

std::expected<void, std::string> CVirtualLight::TurnOff() noexcept
{
    m_bOn = false;
    return {};
}

bool CVirtualLight::IsOn() const noexcept
{
    return m_bOn;
}
