#include "CameraWiring.h"

#include <memory>
#include <utility>

#include <spdlog/fwd.h>

#include "GigECameraNetwork.h"
#include "ICameraNetwork.h"

std::unique_ptr<ICameraNetwork> wiring::CreateCameraNetwork(std::shared_ptr<spdlog::logger> pLogger)
{
    return std::make_unique<CGigECameraNetwork>(std::move(pLogger));
}
