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

class CCameraHub;

/**
 * @brief The cameras that the camera code of `devices/` reaches, which any thread may use. It uses the camera SDK from the first search or connection until it is destroyed, which must not happen before all cameras are disconnected.
 */
class CGigECameraGateway final : public ICameraGateway
{
public:
    /**
     * @param pLogger Logger for the camera code, never null.
     */
    explicit CGigECameraGateway(std::shared_ptr<spdlog::logger> pLogger);
    ~CGigECameraGateway() override;

    CGigECameraGateway(const CGigECameraGateway&) = delete;
    CGigECameraGateway& operator=(const CGigECameraGateway&) = delete;
    CGigECameraGateway(CGigECameraGateway&&) = delete;
    CGigECameraGateway& operator=(CGigECameraGateway&&) = delete;

    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

private:
    const std::unique_ptr<CCameraHub> m_pHub;
};
