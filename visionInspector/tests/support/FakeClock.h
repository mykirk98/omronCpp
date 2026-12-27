#pragma once

#include "IClock.h"
#include "LocalTime.h"

/**
 * @brief A clock that stands still.
 */
class CFakeClock final : public IClock
{
public:
    /**
     * @param now Time that the clock always shows.
     */
    explicit CFakeClock(const LocalTime& now) noexcept
        : m_now{now}
    {
    }

    [[nodiscard]] LocalTime Now() const override
    {
        return m_now;
    }

private:
    const LocalTime m_now;
};
