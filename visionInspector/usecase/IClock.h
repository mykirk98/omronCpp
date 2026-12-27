#pragma once

#include "LocalTime.h"

/**
 * @brief Tells the time. Several threads may use one object at once.
 */
class IClock
{
public:
    virtual ~IClock() = default;

    IClock(const IClock&) = delete;
    IClock& operator=(const IClock&) = delete;
    IClock(IClock&&) = delete;
    IClock& operator=(IClock&&) = delete;

    /**
     * @brief Read the clock.
     * @return The local time at this moment.
     */
    [[nodiscard]] virtual LocalTime Now() const = 0;

protected:
    IClock() = default;
};
