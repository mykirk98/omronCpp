#pragma once

#include <expected>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "IReferenceRepository.h"
#include "Mode.h"
#include "Reference.h"

/**
 * @brief What one call of `CFakeReferenceRepository::Save` got.
 */
struct SavedReference
{
    Mode mode = Mode::Dataset; ///< Mode that the reference was made in
    CReference reference;      ///< Reference to save
};

/**
 * @brief Reference files in memory, none at first. Loading gives what was saved last.
 */
class CFakeReferenceRepository final : public IReferenceRepository
{
public:
    /**
     * @brief Set what loading gives until the reference of the mode is saved.
     * @param mode Mode of the reference.
     * @param result A reference, nothing as if there were no file, or the cause why it cannot be read.
     */
    void SetLoadResult(Mode mode, std::expected<std::optional<CReference>, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_loadResults.insert_or_assign(mode, std::move(result));
    }

    /**
     * @brief Set whether saving works from now on.
     * @param result Nothing when it works, or the cause why it does not.
     */
    void SetSaveResult(std::expected<void, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_saveResult = std::move(result);
    }

    /**
     * @brief Tell which references the code under test loaded.
     * @return Modes in the order of the calls.
     */
    [[nodiscard]] std::vector<Mode> GetLoadedModes() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_loadedModes;
    }

    /**
     * @brief Tell which references the code under test tried to save.
     * @return What every call got, in the order of the calls, with those that failed.
     */
    [[nodiscard]] std::vector<SavedReference> GetSaves() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_saves;
    }

    [[nodiscard]] std::expected<std::optional<CReference>, std::string> Load(Mode mode) const override
    {
        const std::scoped_lock lock{m_mutex};
        m_loadedModes.push_back(mode);
        const auto found = m_loadResults.find(mode);
        if (found == m_loadResults.end())
        {
            return std::nullopt;
        }

        return found->second;
    }

    [[nodiscard]] std::expected<void, std::string> Save(Mode mode, const CReference& reference) override
    {
        const std::scoped_lock lock{m_mutex};
        m_saves.push_back({.mode = mode, .reference = reference});
        if (m_saveResult)
        {
            m_loadResults.insert_or_assign(mode, reference);
        }

        return m_saveResult;
    }

private:
    mutable std::mutex m_mutex;
    std::map<Mode, std::expected<std::optional<CReference>, std::string>> m_loadResults;
    std::expected<void, std::string> m_saveResult;
    mutable std::vector<Mode> m_loadedModes;
    std::vector<SavedReference> m_saves;
};
