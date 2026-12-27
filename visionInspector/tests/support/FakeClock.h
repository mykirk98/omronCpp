#pragma once

#include <functional>
#include <utility>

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

    /**
     * @brief Run code whenever somebody asks for the time, such as code that waits.
     * @param onNow Runs on the thread that asks, before it gets the time; set it while nobody asks.
     */
    void SetOnNow(std::function<void()> onNow)
    {
        m_onNow = std::move(onNow);
    }

    [[nodiscard]] LocalTime Now() const override
    {
        if (m_onNow)
        {
            m_onNow();
        }

        return m_now;
    }

private:
    const LocalTime m_now;
    std::function<void()> m_onNow;
};
