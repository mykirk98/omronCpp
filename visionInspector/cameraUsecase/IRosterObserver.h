#pragma once

#include <optional>
#include <string>
#include <vector>

struct CameraRow;

/**
 * @brief Gets the list of cameras each time it changes. Several threads may call it, so it copies what it needs, returns at once and calls nothing of the camera workspace.
 */
class IRosterObserver
{
public:
    virtual ~IRosterObserver() = default;

    IRosterObserver(const IRosterObserver&) = delete;
    IRosterObserver& operator=(const IRosterObserver&) = delete;
    IRosterObserver(IRosterObserver&&) = delete;
    IRosterObserver& operator=(IRosterObserver&&) = delete;

    /**
     * @brief Take the new list of cameras.
     * @param rows Every line of the list, in the order of the names.
     * @param selectedSerialNumber Serial number of the selected camera, or nothing when none is selected.
     */
    virtual void OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) = 0;

protected:
    IRosterObserver() = default;
};
