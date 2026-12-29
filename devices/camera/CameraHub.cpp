#include "CameraHub.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>

#include <StApi_TL.h>
#include <spdlog/logger.h>

#include "CameraConnection.h"
#include "CameraFailure.h"
#include "CameraInfo.h"
#include "GigECamera.h"
#include "GigEUtil.h"
#include "LinkSpeed.h"
#include "config.h"

static constexpr std::chrono::milliseconds PAUSE_BEFORE_SEARCH{200};

/**
 * @brief Place in the lists of the SDK where a camera is until the next search.
 */
struct CameraPosition
{
    StApi::IStInterface* pInterface = nullptr; ///< Network interface that found the camera
    uint32_t deviceIndex = 0;                  ///< Position in the list of the interface
};

/**
 * @brief Tell whether a search has to end before it calls the SDK again.
 * @param deadline Moment at which the time for the search is over
 * @param stopToken Stop that the caller may have requested
 * @param sActivity What the search has just done, such as `reading a camera`
 * @return Why the search has to end, or nothing when it may go on
 */
static std::optional<CameraFailure> GetInterruption(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken, std::string_view sActivity)
{
    if (stopToken.stop_requested())
    {
        return CameraFailure{.kind = CameraFailureKind::Stopped};
    }
    if (std::chrono::steady_clock::now() >= deadline)
    {
        return CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("time ran out while {}", sActivity)};
    }
    return std::nullopt;
}

static std::string ReadId(const StApi::IStInterface& networkInterface)
{
    return networkInterface.GetIStInterfaceInfo()->GetID().c_str();
}

static NetworkPort ReadPort(StApi::IStInterface& networkInterface)
{
    const GenApi::CIntegerPtr pHostAddress(networkInterface.GetIStPort()->GetINodeMap()->GetNode(GEV_INTERFACE_SUBNET_IP_ADDRESS));
    return NetworkPort{.sId = ReadId(networkInterface),
                       .sName = networkInterface.GetIStInterfaceInfo()->GetDisplayName().c_str(),
                       .linkBitsPerSecond = net::ReadLinkSpeed(static_cast<uint32_t>(pHostAddress->GetValue()))};
}

static bool IsUsedByOtherProgram(const StApi::IStDeviceInfo& device)
{
    const STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS status = device.GetAccessStatus();
    // A camera that another program controls still lets everyone read it.
    return status == STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_READONLY || status == STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_BUSY;
}

static CameraInfo ReadCamera(const StApi::IStDeviceInfo& device, const std::string& sPortId)
{
    CameraInfo camera{.sSerialNumber = device.GetSerialNumber().c_str(), .sModelName = device.GetModel().c_str(), .sPortId = sPortId, .bInUse = IsUsedByOtherProgram(device)};
    if (const auto it = CAMERA_MAP.find(camera.sSerialNumber); it != CAMERA_MAP.end())
    {
        camera.sTableName = it->second.second;
    }
    return camera;
}

/**
 * @brief The networks as the SDK shows them, used by one thread at a time because connecting selects a camera in the settings of its network interface. Its functions throw the exceptions of the SDK.
 */
class CCameraHub::CNetworks final
{
public:
    /**
     * @brief Search every network and read what it found.
     * @param deadline Moment at which the time for the search is over
     * @param stopToken Ends the search early
     * @return Cameras and ports, or why the search ended before
     * @throws GenICam::GenericException when a function of the SDK fails
     */
    std::expected<HubSurvey, CameraFailure> Survey(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
    {
        const std::scoped_lock lock{m_mutex};
        if (std::optional<CameraFailure> interruption = GetInterruption(deadline, stopToken, m_sdk ? "waiting for the SDK" : "starting the SDK"))
        {
            return std::unexpected(*std::move(interruption));
        }

        const auto getInterruption = [deadline, &stopToken] { return GetInterruption(deadline, stopToken, "searching the networks"); };
        Search([&getInterruption] { return getInterruption().has_value(); });
        if (std::optional<CameraFailure> interruption = getInterruption())
        {
            return std::unexpected(*std::move(interruption));
        }
        return ReadLists(deadline, stopToken);
    }

    /**
     * @brief Connect to a camera, and let other threads use the networks during each pause between two attempts.
     * @param camera Object to connect
     * @param sSerialNumber Serial number of the camera
     * @param deadline Moment after which no further attempt begins
     * @param stopToken Ends the connecting early, once the attempt that is under way has ended
     * @return Nothing, or why it could not connect
     * @throws GenICam::GenericException when the networks cannot be searched
     */
    std::expected<void, CameraFailure> Connect(CGigECamera& camera, const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
    {
        std::unique_lock lock{m_mutex};
        if (stopToken.stop_requested())
        {
            return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
        }

        const std::expected<CameraPosition, CameraFailure> position = WaitForCamera(lock, sSerialNumber, deadline, stopToken);
        if (!position)
        {
            return std::unexpected(position.error());
        }

        // The SDK does not promise that its lists stay as they are while another thread searches.
        const std::string sInterfaceId = ReadId(*position->pInterface);
        const auto pause = [this, &lock, &stopToken, &sInterfaceId](std::chrono::steady_clock::time_point end) {
            CGigEUtil::WaitUntil(lock, end, stopToken);
            return FindInterface(sInterfaceId);
        };
        const std::chrono::milliseconds timeLeft = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        return camera.Connect(position->pInterface, position->deviceIndex, timeLeft, stopToken, pause);
    }

private:
    /**
     * @brief The SDK while it runs. Its members end in the order that the SDK needs, the last one first.
     */
    struct RunningSdk
    {
        const StApi::CStApiAutoInit stApi;                                                                                            ///< Use of the SDK
        const StApi::CIStSystemPtr pSystem{StApi::CreateIStSystem(StApi::StSystemVendor_Default, StApi::StInterfaceType_GigEVision)}; ///< System with the network interfaces
    };

    /**
     * @brief Bring the lists of network interfaces and cameras up to date, starting the SDK if it does not run yet.
     * @param isOver Tells between two networks whether to leave the others out
     * @throws GenICam::GenericException when a function of the SDK fails
     */
    void Search(const std::function<bool()>& isOver)
    {
        if (!m_sdk)
        {
            // Opening the system already searches every network.
            m_sdk.emplace();
            return;
        }

        StApi::IStSystem& system = *m_sdk->pSystem;
        system.UpdateInterfaceList();
        for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount() && !isOver(); ++interfaceIndex)
        {
            system.GetIStInterface(interfaceIndex)->UpdateDeviceList();
        }
    }

    std::expected<HubSurvey, CameraFailure> ReadLists(std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
    {
        HubSurvey survey;
        StApi::IStSystem& system = *m_sdk->pSystem;
        for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount(); ++interfaceIndex)
        {
            StApi::IStInterface& networkInterface = *system.GetIStInterface(interfaceIndex);
            if (networkInterface.GetDeviceCount() == 0)
            {
                continue;
            }

            survey.ports.push_back(ReadPort(networkInterface));
            for (uint32_t deviceIndex = 0; deviceIndex < networkInterface.GetDeviceCount(); ++deviceIndex)
            {
                survey.cameras.push_back(ReadCamera(*networkInterface.GetIStDeviceInfo(deviceIndex), survey.ports.back().sId));
                if (std::optional<CameraFailure> interruption = GetInterruption(deadline, stopToken, "reading a camera"))
                {
                    return std::unexpected(*std::move(interruption));
                }
            }
        }
        return survey;
    }

    /**
     * @brief Find a camera, and search the networks again for as long as it is not there.
     * @param lock Lock of the networks, which is open during each pause between two searches
     * @param sSerialNumber Serial number of the camera
     * @param deadline Moment after which no further search begins
     * @param stopToken Ends the wait early, once the search that is under way has ended
     * @return Where the camera is, or why it was not found
     * @throws GenICam::GenericException when a function of the SDK fails
     */
    std::expected<CameraPosition, CameraFailure> WaitForCamera(std::unique_lock<std::mutex>& lock, const std::string& sSerialNumber, std::chrono::steady_clock::time_point deadline, const std::stop_token& stopToken)
    {
        const auto isStopped = [&stopToken] { return stopToken.stop_requested(); };
        // The last search may be long ago.
        Search(isStopped);
        std::optional<CameraPosition> position = FindCamera(sSerialNumber);
        while (!position)
        {
            if (!CGigEUtil::WaitUntil(lock, std::min(std::chrono::steady_clock::now() + PAUSE_BEFORE_SEARCH, deadline), stopToken))
            {
                return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
            }
            Search(isStopped);
            position = FindCamera(sSerialNumber);
            if (!position && std::chrono::steady_clock::now() >= deadline)
            {
                return std::unexpected(CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("The camera {} could not be found.", sSerialNumber)});
            }
        }
        return *position;
    }

    std::optional<CameraPosition> FindCamera(const std::string& sSerialNumber) const
    {
        StApi::IStSystem& system = *m_sdk->pSystem;
        for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount(); ++interfaceIndex)
        {
            StApi::IStInterface* pInterface = system.GetIStInterface(interfaceIndex);
            for (uint32_t deviceIndex = 0; deviceIndex < pInterface->GetDeviceCount(); ++deviceIndex)
            {
                if (sSerialNumber == pInterface->GetIStDeviceInfo(deviceIndex)->GetSerialNumber().c_str())
                {
                    return CameraPosition{.pInterface = pInterface, .deviceIndex = deviceIndex};
                }
            }
        }
        return std::nullopt;
    }

    StApi::IStInterface* FindInterface(const std::string& sId) const
    {
        StApi::IStSystem& system = *m_sdk->pSystem;
        for (uint32_t interfaceIndex = 0; interfaceIndex < system.GetInterfaceCount(); ++interfaceIndex)
        {
            StApi::IStInterface* pInterface = system.GetIStInterface(interfaceIndex);
            if (ReadId(*pInterface) == sId)
            {
                return pInterface;
            }
        }
        return nullptr;
    }

    std::mutex m_mutex;
    std::optional<RunningSdk> m_sdk;
};

CCameraHub::CCameraHub(std::shared_ptr<spdlog::logger> pLogger)
    : m_pLogger(std::move(pLogger)),
      m_pNetworks(std::make_unique<CNetworks>())
{
}

CCameraHub::~CCameraHub() = default;

std::expected<HubSurvey, CameraFailure> CCameraHub::Find(std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    try
    {
        std::expected<HubSurvey, CameraFailure> survey = m_pNetworks->Survey(deadline, stopToken);
        if (survey)
        {
            for (const CameraInfo& camera : survey->cameras)
            {
                m_pLogger->info("[CameraHub] Found camera {} (model \"{}\", name \"{}\").", camera.sSerialNumber, camera.sModelName, camera.sTableName);
            }
        }
        return survey;
    }
    catch (const GenICam::GenericException& e)
    {
        // A caller that stopped waiting does not count the end of the last call as a failure.
        const CameraFailureKind kind = stopToken.stop_requested() ? CameraFailureKind::Stopped : CameraFailureKind::Failed;
        return std::unexpected(CameraFailure{.kind = kind, .sCause = e.GetDescription()});
    }
}

std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> CCameraHub::Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    const std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + timeout;
    const auto connect = [this, &sSerialNumber, deadline, &stopToken](CGigECamera& camera) { return m_pNetworks->Connect(camera, sSerialNumber, deadline, stopToken); };
    std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> connection = CCameraConnection::Make(connect, m_pLogger);
    // For a caller that stopped waiting, it does not matter how the last attempt ended.
    if (stopToken.stop_requested())
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::Stopped});
    }
    return connection;
}
