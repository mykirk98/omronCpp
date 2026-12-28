#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <vector>

#include <spdlog/fwd.h>

#include "CameraFailure.h"
#include "CameraInfo.h"

namespace gige
{

/**
 * @brief Find the cameras on every network without connecting to any and without changing a setting or an IP address.
 * @param timeout Time after which the failure is `TimedOut`, noticed once the SDK function that is running has returned
 * @param stopToken Makes the failure `Stopped`, once the SDK function that is running has returned
 * @param pLogger Logger for the cameras that were found, never null
 * @return Cameras in no particular order, where one may appear more than once, empty when there is none; or the failure, which is not logged
 */
[[nodiscard]] std::expected<std::vector<CameraInfo>, CameraFailure> FindCameras(std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger);

} // namespace gige
