#include "CameraWiring.h"

#include <memory>

#include <spdlog/fwd.h>

#include "ICameraGateway.h"

std::unique_ptr<ICameraGateway> wiring::CreateCameraGateway(std::shared_ptr<spdlog::logger> /*pLogger*/)
{
    return nullptr;
}
