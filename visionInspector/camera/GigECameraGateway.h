#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <vector>

#include <spdlog/fwd.h>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "ICameraGateway.h"
#include "IConnectedCamera.h"

/**
 * @brief The cameras that the camera code of `devices/` reaches. It uses the camera SDK only while it searches or a camera is connected.
 */
class CGigECameraGateway final : public ICameraGateway
{
public:
    /**
     * @param pLogger Logger for the camera code, never null.
     */
    explicit CGigECameraGateway(std::shared_ptr<spdlog::logger> pLogger) noexcept;

    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

private:
    const std::shared_ptr<spdlog::logger> m_pLogger;
};
