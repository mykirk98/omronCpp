#pragma once

#include <expected>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "ILight.h"

/**
 * @brief A light in memory. Turning it on and off works at first.
 */
class CFakeLight final : public ILight
{
public:
    /**
     * @param calls List that gets the line `TurnOn` or `TurnOff` for every call; read it only while nobody calls a fake that shares it.
     */
    explicit CFakeLight(std::vector<std::string>& calls) noexcept
        : m_calls{calls}
    {
    }

    /**
     * @brief Set whether turning the light on works from now on.
     * @param result Nothing when it works, or the cause why it does not.
     */
    void SetTurnOnResult(std::expected<void, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_turnOnResult = std::move(result);
    }

    /**
     * @brief Set whether turning the light off works from now on.
     * @param result Nothing when it works, or the cause why it does not.
     */
    void SetTurnOffResult(std::expected<void, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_turnOffResult = std::move(result);
    }

    [[nodiscard]] std::expected<void, std::string> TurnOn() override
    {
        m_calls.emplace_back("TurnOn");
        const std::scoped_lock lock{m_mutex};
        return m_turnOnResult;
    }

    [[nodiscard]] std::expected<void, std::string> TurnOff() override
    {
        m_calls.emplace_back("TurnOff");
        const std::scoped_lock lock{m_mutex};
        return m_turnOffResult;
    }

private:
    std::vector<std::string>& m_calls;
    std::mutex m_mutex;
    std::expected<void, std::string> m_turnOnResult;
    std::expected<void, std::string> m_turnOffResult;
};
