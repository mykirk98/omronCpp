#include "CameraWiring.h"

#include <memory>

#include <spdlog/fwd.h>

#include "ICameraNetwork.h"

std::unique_ptr<ICameraNetwork> wiring::CreateCameraNetwork(std::shared_ptr<spdlog::logger> /*pLogger*/)
{
    return nullptr;
}
