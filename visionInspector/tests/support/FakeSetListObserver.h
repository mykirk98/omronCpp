#pragma once

#include <cstddef>
#include <filesystem>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ISetListObserver.h"
#include "SyncSet.h"

/**
 * @brief Observer that collects in memory what happens to the list of sets. Several threads may use one object at once.
 */
class CFakeSetListObserver final : public ISetListObserver
{
public:
    /**
     * @brief Run code in the middle of every call, such as code that looks at what was done until then or that waits.
     * @param onCall Gets the line that `GetCalls` has of the call after it, on the thread that calls; set it while nobody calls.
     */
    void SetOnCall(std::function<void(const std::string& sCall)> onCall)
    {
        m_onCall = std::move(onCall);
    }

    /**
     * @brief Tell what the code under test reported so far.
     * @return One line for each call in their order, which is `Capturing 3`, `Capturing nothing`, `Cleared /captures/2026-12-29_14-03-26` or `Added 3`.
     */
    [[nodiscard]] std::vector<std::string> GetCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls;
    }

    /**
     * @brief Tell which sets a person sees now.
     * @return Every set that was added since the list was cleared last.
     */
    [[nodiscard]] std::vector<SyncSet> GetSets() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_sets;
    }

    void OnCaptureChanged(const std::optional<size_t>& capturingSetNumber) override
    {
        Note(capturingSetNumber ? std::format("Capturing {}", *capturingSetNumber) : "Capturing nothing", [] {});
    }

    void OnSetsCleared(const std::filesystem::path& folder) override
    {
        Note(std::format("Cleared {}", folder.string()), [this] { m_sets.clear(); });
    }

    void OnSetAdded(const SyncSet& set) override
    {
        Note(std::format("Added {}", set.number), [this, &set] { m_sets.push_back(set); });
    }

private:
    /** @brief Note a call and change the list with it. */
    void Note(const std::string& sCall, const std::function<void()>& change)
    {
        // Without the lock, because this code may look at the calls or wait for another thread that calls.
        if (m_onCall)
        {
            m_onCall(sCall);
        }

        const std::scoped_lock lock{m_mutex};
        m_calls.push_back(sCall);
        change();
    }

    std::function<void(const std::string& sCall)> m_onCall;
    mutable std::mutex m_mutex; // Guards everything below.
    std::vector<std::string> m_calls;
    std::vector<SyncSet> m_sets;
};
