#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <span>
#include <stop_token>
#include <string>

#include <spdlog/fwd.h>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "ICameraNetwork.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"

class CCameraHub;

/**
 * @brief The cameras that the camera code of `devices/` reaches. It uses the camera SDK from the first search or connection until it is destroyed, which must not happen before every camera from `Open` is destroyed.
 */
class CGigECameraNetwork final : public ICameraNetwork
{
public:
    /**
     * @param pLogger Logger for the camera code, never null.
     */
    explicit CGigECameraNetwork(std::shared_ptr<spdlog::logger> pLogger);
    ~CGigECameraNetwork() override;

    CGigECameraNetwork(const CGigECameraNetwork&) = delete;
    CGigECameraNetwork& operator=(const CGigECameraNetwork&) = delete;
    CGigECameraNetwork(CGigECameraNetwork&&) = delete;
    CGigECameraNetwork& operator=(CGigECameraNetwork&&) = delete;

    [[nodiscard]] std::expected<NetworkSurvey, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<void, CameraError> SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending) override;

private:
    const std::unique_ptr<CCameraHub> m_pHub;
};
