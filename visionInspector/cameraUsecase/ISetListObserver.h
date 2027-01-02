#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>

struct SyncSet;

/**
 * @brief Gets what happens to the list of sets while the program captures one, one call after the other in the order of the changes. Several threads may call it, so it copies what it needs, returns at once and calls nothing of the camera workspace.
 */
class ISetListObserver
{
public:
    virtual ~ISetListObserver() = default;

    ISetListObserver(const ISetListObserver&) = delete;
    ISetListObserver& operator=(const ISetListObserver&) = delete;
    ISetListObserver(ISetListObserver&&) = delete;
    ISetListObserver& operator=(ISetListObserver&&) = delete;

    /**
     * @brief Take which set the program captures, when it was requested and when the capture is over, also when that made no set.
     * @param capturingSetNumber Number of the requested set in its folder, from 1, or nothing when the capture is over and its cameras can be used again.
     */
    virtual void OnCaptureChanged(const std::optional<size_t>& capturingSetNumber) = 0;

    /**
     * @brief Take that the list is empty, because the sets go into a new folder from now on.
     * @param folder Full path of the new folder, which holds one folder for each camera.
     */
    virtual void OnSetsCleared(const std::filesystem::path& folder) = 0;

    /**
     * @brief Take a new set, which goes to the end of the list.
     * @param set The new set, of which at least one image was saved.
     */
    virtual void OnSetAdded(const SyncSet& set) = 0;

protected:
    ISetListObserver() = default;
};
