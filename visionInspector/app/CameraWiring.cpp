#include "CameraWiring.h"

#include <memory>
#include <utility>

#include <spdlog/fwd.h>

#include "GigECameraGateway.h"
#include "ICameraGateway.h"

std::unique_ptr<ICameraGateway> wiring::CreateCameraGateway(std::shared_ptr<spdlog::logger> pLogger)
{
    return std::make_unique<CGigECameraGateway>(std::move(pLogger));
}
