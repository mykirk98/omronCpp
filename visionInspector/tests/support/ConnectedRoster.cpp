#include "ConnectedRoster.h"

#include <algorithm>
#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeFrameObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakeRosterObserver.h"
#include "ILiveCamera.h"

/** @brief Longest time for a connection, which only shows in the calls of the fake. */
static constexpr std::chrono::seconds CONNECT_TIMEOUT{30};

CConnectedRoster::CConnectedRoster()
{
    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
}

void CConnectedRoster::Connect(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now)
{
    static_cast<void>(m_roster.Check(sSerialNumber));
    Settle(now);
    if (GetRow(sSerialNumber).status != CameraStatus::Connected)
    {
        throw std::logic_error{sSerialNumber + " could not be connected for the test"};
    }
}

void CConnectedRoster::Settle(std::chrono::steady_clock::time_point now)
{
    while (std::optional<LinkTask> task = m_roster.TakeLinkTask(now))
    {
        std::visit([this, now](auto& chosen) { Do(chosen, now); }, *task);
    }
}

std::unique_ptr<CCheckedCamera> CConnectedRoster::Open(const std::string& sSerialNumber)
{
    return TryOpen(GetCamera(sSerialNumber).GetCamera(), std::stop_token{}).value();
}

CCameraRoster& CConnectedRoster::GetRoster() noexcept
{
    return m_roster;
}

CFakeCameraNetwork& CConnectedRoster::GetNetwork() noexcept
{
    return m_network;
}

CFakeLiveCamera& CConnectedRoster::GetCamera(const std::string& sSerialNumber)
{
    return m_network.GetCamera(sSerialNumber);
}

CameraRow CConnectedRoster::GetRow(const std::string& sSerialNumber) const
{
    const std::vector<RosterChangedCall> calls = m_rosterObserver.GetCalls();
    const std::vector<CameraRow>& rows = calls.back().rows;
    const auto row = std::ranges::find_if(rows, [&sSerialNumber](const CameraRow& candidate) { return candidate.camera.sSerialNumber == sSerialNumber; });
    if (row == rows.end())
    {
        throw std::out_of_range{sSerialNumber + " is not in the list"};
    }

    return *row;
}

const CFakeRosterObserver& CConnectedRoster::GetRosterObserver() const noexcept
{
    return m_rosterObserver;
}

const CFakeCameraSettingsObserver& CConnectedRoster::GetSettingsObserver() const noexcept
{
    return m_settingsObserver;
}

const CFakeFrameObserver& CConnectedRoster::GetFrameObserver() const noexcept
{
    return m_frameObserver;
}

CameraObservers CConnectedRoster::GetCameraObservers() noexcept
{
    return {.settings = m_settingsObserver, .frames = m_frameObserver};
}

CFakeLogger& CConnectedRoster::GetLogger() noexcept
{
    return m_logger;
}

std::expected<std::unique_ptr<CCheckedCamera>, CameraError> CConnectedRoster::TryOpen(const CameraDescriptor& camera, std::stop_token stopToken)
{
    return m_network.Open(camera, CONNECT_TIMEOUT, std::move(stopToken))
        .and_then([this, &camera](std::unique_ptr<ILiveCamera> pConnection) { return CCheckedCamera::Create(camera, std::move(pConnection), GetCameraObservers(), m_logger); })
        .and_then([](std::unique_ptr<CCheckedCamera> pCamera) -> std::expected<std::unique_ptr<CCheckedCamera>, CameraError> {
            const std::expected<void, CameraError> started = pCamera->SyncClock().and_then([&pCamera] { return pCamera->Shoot(ShootingMode::Continuous); });
            if (!started)
            {
                return std::unexpected{started.error()};
            }

            return pCamera;
        });
}

void CConnectedRoster::Do(CloseTask& task, std::chrono::steady_clock::time_point /*now*/)
{
    static_cast<void>(task.pCamera->Restore());
    task.pCamera.reset();
}

void CConnectedRoster::Do(DropTask& task, std::chrono::steady_clock::time_point /*now*/)
{
    task.pDead.reset();
}

void CConnectedRoster::Do(ConnectTask& task, std::chrono::steady_clock::time_point now)
{
    std::expected<std::unique_ptr<CCheckedCamera>, CameraError> camera = TryOpen(task.camera, task.unchecked);
    if (camera)
    {
        // Comes back, and is disconnected here, when its check was removed meanwhile.
        static_cast<void>(m_roster.Admit(std::move(*camera), now));
    }
    else
    {
        m_roster.Refuse(task.camera.sSerialNumber);
    }
}

void CConnectedRoster::Do(ReconnectTask& task, std::chrono::steady_clock::time_point now)
{
    std::expected<std::unique_ptr<ILiveCamera>, CameraError> connection = m_network.Open(task.camera, CONNECT_TIMEOUT, task.unchecked);
    if (connection)
    {
        static_cast<void>(m_roster.Readmit(task.camera.sSerialNumber, std::move(*connection), now));
    }
}
