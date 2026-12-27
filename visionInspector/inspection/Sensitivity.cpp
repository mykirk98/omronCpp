#include "Sensitivity.h"

#include <optional>

CSensitivity::CSensitivity() noexcept
    : CSensitivity{INITIAL}
{
}

CSensitivity::CSensitivity(int iLevel) noexcept
    : m_iLevel{iLevel}
{
}

std::optional<CSensitivity> CSensitivity::FromLevel(int iLevel) noexcept
{
    if (iLevel < LOWEST || iLevel > HIGHEST)
    {
        return std::nullopt;
    }

    return CSensitivity{iLevel};
}

int CSensitivity::GetLevel() const noexcept
{
    return m_iLevel;
}
