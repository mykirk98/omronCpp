#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <stop_token>
#include <utility>
#include <vector>

#include "IImageFolder.h"

/**
 * @brief Folders in memory. A folder without a list of files is unreadable, as if it did not exist.
 */
class CFakeImageFolder final : public IImageFolder
{
public:
    /**
     * @brief Give a folder its files.
     * @param folder Full path of the folder.
     * @param files Paths from the folder on, in the order in which the code under test gets them.
     */
    void SetFiles(const std::filesystem::path& folder, std::vector<std::filesystem::path> files)
    {
        const std::scoped_lock lock{m_mutex};
        m_files.insert_or_assign(folder, std::move(files));
    }

    /**
     * @brief Run code in the middle of every listing, such as code that requests a stop.
     * @param onList Runs on the thread that lists, before the stop token is checked; set it while nothing is being listed.
     */
    void SetOnList(std::function<void()> onList)
    {
        m_onList = std::move(onList);
    }

    /**
     * @brief Tell which folders the code under test tried to list.
     * @return Folders in the order of the calls, with those that were unreadable or stopped.
     */
    [[nodiscard]] std::vector<std::filesystem::path> GetListedFolders() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_listedFolders;
    }

    [[nodiscard]] std::expected<std::vector<std::filesystem::path>, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const override
    {
        RecordListing(folder);
        if (m_onList)
        {
            m_onList();
        }

        if (stopToken.stop_requested())
        {
            return std::unexpected{ListFailure::Stopped};
        }

        const std::scoped_lock lock{m_mutex};
        const auto found = m_files.find(folder);
        if (found == m_files.end())
        {
            return std::unexpected{ListFailure::Unreadable};
        }

        return found->second;
    }

private:
    void RecordListing(const std::filesystem::path& folder) const
    {
        const std::scoped_lock lock{m_mutex};
        m_listedFolders.push_back(folder);
    }

    mutable std::mutex m_mutex;
    std::map<std::filesystem::path, std::vector<std::filesystem::path>> m_files;
    std::function<void()> m_onList;
    mutable std::vector<std::filesystem::path> m_listedFolders;
};
