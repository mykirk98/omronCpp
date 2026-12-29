#pragma once

#include <memory>

#include <spdlog/fwd.h>

#include "ICameraNetwork.h"

namespace wiring
{
/**
 * @brief Create the way to the cameras, which does not use the camera SDK before it is asked for a camera.
 * @param pLogger Logger for the camera code, never null.
 * @return The way to the cameras, or `nullptr` in a program that was built without the camera SDK.
 */
[[nodiscard]] std::unique_ptr<ICameraNetwork> CreateCameraNetwork(std::shared_ptr<spdlog::logger> pLogger);
} // namespace wiring
