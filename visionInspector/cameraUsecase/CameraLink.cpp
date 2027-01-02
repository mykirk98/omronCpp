#include "CameraLink.h"

#include <chrono>
#include <expected>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "ICameraNetwork.h"
#include "ILiveCamera.h"
#include "ILogger.h"
#include "LogEvent.h"
#include "Notice.h"
#include "Overloaded.h"
#include "SettingRules.h"

/** @brief Log something that happened with a camera. */
static void LogCameraEvent(ILogger& logger, LogLevel level, std::string_view event, const CameraDescriptor& camera)
{
    LogEvent(logger, level, event, {{.key = "camera", .sValue = GetCameraName(camera)}});
}

/** @brief Let a camera that was just connected send images one after the other, but not so many that its port could not carry those of the others. */
static std::expected<void, CameraError> StartShooting(CCheckedCamera& camera)
{
    std::expected<void, CameraError> shooting = camera.Shoot(ShootingMode::Continuous);
    const std::optional<int> frameRate = tuning::GetInitialFrameRate(camera.GetFormat().bytesPerFrame, camera.GetSettings().frameRate.value);
    if (!shooting || !frameRate)
    {
        return shooting;
    }

    return camera.Change(CameraSetting::FrameRate, *frameRate, ChangedBy::Program);
}

CCameraLink::CCameraLink(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraNetwork& network, const CameraObservers& observers, ILogger& logger)
    : m_roster{roster},
      m_notices{notices},
      m_network{network},
      m_observers{observers},
      m_logger{logger}
{
}

void CCameraLink::Check(const std::string& sSerialNumber)
{
    static_cast<void>(m_roster.Check(sSerialNumber));
}

void CCameraLink::Uncheck(const std::string& sSerialNumber)
{
    if (m_roster.Uncheck(sSerialNumber))
    {
        m_notices.ResolveCameraLost(sSerialNumber);
        m_notices.ResolveImagesNotReceived(sSerialNumber);
    }
}

bool CCameraLink::SettleNext(std::chrono::steady_clock::time_point now, std::stop_token stopToken)
{
    if (stopToken.stop_requested())
    {
        // CloseAll is next, and it disconnects the cameras side by side.
        return false;
    }

    const std::chrono::steady_clock::duration clockOffset = now - std::chrono::steady_clock::now();
    std::optional<LinkTask> task = m_roster.TakeLinkTask(now);
    if (!task)
    {
        return false;
    }

    std::visit(Overloaded{
                   [this](CloseTask& close) { Close(std::move(close.pCamera)); },
                   [](DropTask& drop) { drop.pDead.reset(); },
                   [&](const ConnectTask& connect) { Connect(connect, clockOffset, stopToken); },
                   [&](const ReconnectTask& reconnect) { Reconnect(reconnect, clockOffset, stopToken); },
               },
               *task);
    return true;
}

void CCameraLink::CloseAll()
{
    std::vector<std::future<void>> closings;
    for (std::unique_ptr<CCheckedCamera>& pCamera : m_roster.TakeAll())
    {
        closings.push_back(std::async(std::launch::async, [this, pClosing = std::move(pCamera)]() mutable { Close(std::move(pClosing)); }));
    }

    // An exception that nobody expected goes on from here instead of ending the program. The other cameras are still
    // disconnected then, because each future waits for its thread before it goes away.
    for (std::future<void>& closing : closings)
    {
        closing.get();
    }
}

void CCameraLink::Connect(const ConnectTask& task, std::chrono::steady_clock::duration clockOffset, const std::stop_token& stopToken)
{
    try
    {
        std::expected<std::unique_ptr<CCheckedCamera>, ConnectFailure> camera = TryToConnect(task, stopToken);
        if (camera)
        {
            // Before others can use the camera, so that the log tells everything in its order.
            LogCameraEvent(m_logger, LogLevel::Info, "camera_connected", task.camera);
            if (std::unique_ptr<CCheckedCamera> pUnchecked = m_roster.Admit(std::move(*camera), std::chrono::steady_clock::now() + clockOffset))
            {
                Close(std::move(pUnchecked));
            }

            return;
        }

        m_roster.Refuse(task.camera.sSerialNumber);
        if (!stopToken.stop_requested() && !task.unchecked.stop_requested())
        {
            m_notices.Show(camera.error().notice, camera.error().sCause);
        }
    }
    catch (...)
    {
        // The connection is gone already. Without this, the camera would be connecting forever.
        m_roster.Refuse(task.camera.sSerialNumber);
        throw;
    }
}

std::expected<std::unique_ptr<CCheckedCamera>, CCameraLink::ConnectFailure> CCameraLink::TryToConnect(const ConnectTask& task, const std::stop_token& stopToken)
{
    const auto fail = [&task](const CameraError& error) {
        return std::unexpected{ConnectFailure{.notice = CameraNotConnected{.sCameraName = GetCameraName(task.camera)}, .sCause = error.sCause}};
    };

    std::expected<std::unique_ptr<ILiveCamera>, CameraError> connection = Open(task.camera, CONNECT_TIMEOUT, task.unchecked, stopToken);
    if (!connection)
    {
        return fail(connection.error());
    }

    if (stopToken.stop_requested() || task.unchecked.stop_requested())
    {
        // The stop came too late for the network, but the camera still has its own values.
        return fail({.kind = CameraErrorKind::Stopped, .sCause = "stop requested"});
    }

    if (const CameraFormat& format = (*connection)->GetFormat(); format.kind == PixelKind::Other)
    {
        return std::unexpected{ConnectFailure{.notice = PixelFormatNotSupported{.camera = task.camera, .sPixelFormat = format.sPixelFormat}, .sCause = "neither 8-bit grey nor 8-bit Bayer"}};
    }

    std::expected<std::unique_ptr<CCheckedCamera>, CameraError> camera = CCheckedCamera::Create(task.camera, std::move(*connection), m_observers, m_logger);
    if (!camera)
    {
        return fail(camera.error());
    }

    // The clock comes first, because cameras need about 20 seconds to agree on one. The sample of the camera maker starts it before the capture too.
    if (const std::expected<void, CameraError> started = (*camera)->SyncClock().and_then([&camera] { return StartShooting(**camera); }); !started)
    {
        Restore(**camera);
        return fail(started.error());
    }

    return std::move(*camera);
}

void CCameraLink::Reconnect(const ReconnectTask& task, std::chrono::steady_clock::duration clockOffset, const std::stop_token& stopToken)
{
    const std::string& sSerialNumber = task.camera.sSerialNumber;
    std::expected<std::unique_ptr<ILiveCamera>, CameraError> connection = Open(task.camera, RETRY_TIMEOUT, task.unchecked, stopToken);
    if (!connection)
    {
        return;
    }

    const std::optional<NotResent> notResent = m_roster.Readmit(sSerialNumber, std::move(*connection), std::chrono::steady_clock::now() + clockOffset);
    if (!notResent)
    {
        return;
    }

    LogCameraEvent(m_logger, LogLevel::Info, "camera_reconnected", task.camera);
    if (notResent->bClockSync)
    {
        LogCameraEvent(m_logger, LogLevel::Warn, "clock_sync_not_resent", task.camera);
    }

    m_notices.ResolveCameraLost(sSerialNumber);
    // With the values of that moment, because CCameraRoster::Use may not give the camera to this thread any more.
    for (const CameraSetting setting : notResent->settings)
    {
        const double usedValue = tuning::GetShownValue(setting, *tuning::FindValue(notResent->used, setting));
        m_notices.Show(CameraValueNotChanged{.camera = task.camera, .setting = setting, .usedValue = usedValue}, "the camera did not take the value again after it was lost");
    }
}

std::expected<std::unique_ptr<ILiveCamera>, CameraError> CCameraLink::Open(const CameraDescriptor& camera, std::chrono::seconds timeout, const std::stop_token& unchecked, const std::stop_token& stopToken)
{
    std::stop_source ended;
    const auto end = [&ended] { ended.request_stop(); };
    const std::stop_callback endWithCheck{unchecked, end};
    const std::stop_callback endWithProgram{stopToken, end};
    return m_network.Open(camera, timeout, ended.get_token());
}

void CCameraLink::Restore(CCheckedCamera& camera)
{
    if (!camera.Restore())
    {
        LogCameraEvent(m_logger, LogLevel::Warn, "camera_values_not_restored", camera.GetCamera());
    }
}

void CCameraLink::Close(std::unique_ptr<CCheckedCamera> pCamera)
{
    const CameraDescriptor camera = pCamera->GetCamera();
    Restore(*pCamera);
    pCamera.reset();
    LogCameraEvent(m_logger, LogLevel::Info, "camera_disconnected", camera);
}
