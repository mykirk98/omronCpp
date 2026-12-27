#pragma once

#include "IClock.h"
#include "LocalTime.h"

/**
 * @brief The clock of the computer, in the time zone that the computer is set to.
 */
class CSystemClock final : public IClock
{
public:
    [[nodiscard]] LocalTime Now() const noexcept override;
};
