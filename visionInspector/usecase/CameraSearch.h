#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include "CameraDescriptor.h"
#include "Notice.h"

class ICameraGateway;
class ILogger;

/**
 * @brief What came of a search for cameras. It is empty after a stop.
 */
struct CameraSearchOutcome
{
    std::vector<CameraDescriptor> cameras; ///< Cameras in the order of their names, each one once
    std::optional<size_t> selectedIndex;   ///< Position of the camera to select, or nothing when there is no camera
    std::optional<Notice> notice;          ///< `CameraNotFound` when there is no camera
};

/**
 * @brief The search for the cameras that a person can choose from. It keeps nothing between two searches.
 */
class CCameraSearch final
{
public:
    static constexpr std::chrono::seconds TIMEOUT{30}; ///< Longest time that a search may take

    /**
     * @param gateway Finds the cameras; must outlive this object.
     * @param logger Gets one line for each search that a stop did not end; must outlive this object.
     */
    CCameraSearch(ICameraGateway& gateway, ILogger& logger);

    /**
     * @brief Find the cameras on the network and choose the one to select.
     * @param lastSerialNumber Serial number of the camera that was used last, which is selected when it is found; otherwise the first one is.
     * @param stopToken A stop ends the search in less than 3 seconds.
     * @return Cameras with the one to select, a notice when there are none, or neither after a stop.
     */
    [[nodiscard]] CameraSearchOutcome Run(const std::optional<std::string>& lastSerialNumber, std::stop_token stopToken);

private:
    ICameraGateway& m_gateway;
    ILogger& m_logger;
};
