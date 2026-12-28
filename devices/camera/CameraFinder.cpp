#include "CameraFinder.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <stop_token>
#include <string_view>
#include <vector>

#include <StApi_TL.h>
#include <spdlog/logger.h>

#include "CameraFailure.h"
#include "CameraInfo.h"
#include "config.h"

/**
 * @brief Tell whether a search has to end before it calls the SDK again.
 * @param deadline Moment at which the time for the search is over
 * @param stopToken Stop that the caller may have requested
 * @param activity What the search has just done, such as `reading a camera`
 * @return Why the search has to end, or nothing when it may go on
 */
static std::optional<CameraFailure> GetInterruption(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken, std::string_view activity)
{
    if (stopToken.stop_requested())
    {
        return CameraFailure{.kind = CameraFailureKind::Stopped};
    }
    if (std::chrono::steady_clock::now() >= deadline)
    {
        return CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("time ran out while {}", activity)};
    }
    return std::nullopt;
}

static CameraInfo ReadCamera(const StApi::IStDeviceInfo& device)
{
    CameraInfo camera{.sSerialNumber = device.GetSerialNumber().c_str(), .sModelName = device.GetModel().c_str()};
    if (const auto it = CAMERA_MAP.find(camera.sSerialNumber); it != CAMERA_MAP.end())
    {
        camera.sTableName = it->second.second;
    }
    return camera;
}

/**
 * @brief Read the cameras that the SDK finds while it opens the system.
 * @param deadline Moment at which the time for the search is over
 * @param stopToken Ends the search early
 * @return Cameras of every network interface, or why the search ended before
 * @throws GenICam::GenericException when a function of the SDK fails
 */
static std::expected<std::vector<CameraInfo>, CameraFailure> ReadCameras(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
{
    if (const std::optional<CameraFailure> interruption = GetInterruption(deadline, stopToken, "starting the SDK"))
    {
        return std::unexpected(*interruption);
    }

    // Opening the system already searches every network, so the lists of cameras are not updated again.
    const StApi::CIStSystemPtr pSystem(StApi::CreateIStSystem(StApi::StSystemVendor_Default, StApi::StInterfaceType_GigEVision));
    if (const std::optional<CameraFailure> interruption = GetInterruption(deadline, stopToken, "searching the networks"))
    {
        return std::unexpected(*interruption);
    }

    std::vector<CameraInfo> cameras;
    for (uint32_t interfaceIndex = 0; interfaceIndex < pSystem->GetInterfaceCount(); ++interfaceIndex)
    {
        const StApi::IStInterface* pInterface = pSystem->GetIStInterface(interfaceIndex);
        for (uint32_t deviceIndex = 0; deviceIndex < pInterface->GetDeviceCount(); ++deviceIndex)
        {
            cameras.push_back(ReadCamera(*pInterface->GetIStDeviceInfo(deviceIndex)));
            if (const std::optional<CameraFailure> interruption = GetInterruption(deadline, stopToken, "reading a camera"))
            {
                return std::unexpected(*interruption);
            }
        }
    }
    return cameras;
}

std::expected<std::vector<CameraInfo>, CameraFailure> gige::FindCameras(std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
    }

    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    try
    {
        // The system is closed before this ends the use of the SDK.
        const StApi::CStApiAutoInit stApi;
        const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = ReadCameras(deadline, stopToken);
        if (cameras)
        {
            for (const CameraInfo& camera : *cameras)
            {
                pLogger->info("[CameraFinder] Found camera {} (model \"{}\", name \"{}\").", camera.sSerialNumber, camera.sModelName, camera.sTableName);
            }
        }
        return cameras;
    }
    catch (const GenICam::GenericException& e)
    {
        // A caller that stopped waiting does not count the end of the last call as a failure.
        const CameraFailureKind kind = stopToken.stop_requested() ? CameraFailureKind::Stopped : CameraFailureKind::Failed;
        return std::unexpected(CameraFailure{.kind = kind, .sCause = e.GetDescription()});
    }
}
