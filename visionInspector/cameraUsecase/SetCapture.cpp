#include "SetCapture.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFrame.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "ICameraNetwork.h"
#include "ICaptureStore.h"
#include "IClock.h"
#include "ILogger.h"
#include "ISetListObserver.h"
#include "ISetRecordWriter.h"
#include "LocalTime.h"
#include "LogEvent.h"
#include "Notice.h"
#include "StorageFailure.h"
#include "SyncSet.h"

/** @brief Log the exception that is being handled, as the thread that runs the jobs does with one that reaches it. */
static void LogUnexpectedError(ILogger& logger)
{
    std::string sCause;
    try
    {
        throw;
    }
    catch (const std::exception& e)
    {
        sCause = e.what();
    }
    catch (...)
    {
        sCause = "not a std::exception";
    }

    LogEvent(logger, LogLevel::Error, "unexpected_error", {{.key = "cause", .sValue = sCause}});
}

/** @brief Do one part after the other, each whatever happened in those before it, and then let the first exception go on after logging all others. */
static void DoAll(ILogger& logger, const std::vector<std::function<void()>>& parts)
{
    std::exception_ptr pFirst;
    for (const std::function<void()>& part : parts)
    {
        try
        {
            part();
        }
        catch (...)
        {
            // Only one can go on, and whoever gets it logs it.
            if (pFirst)
            {
                LogUnexpectedError(logger);
            }
            else
            {
                pFirst = std::current_exception();
            }
        }
    }

    if (pFirst)
    {
        std::rethrow_exception(pFirst);
    }
}

/** @brief Put a cause behind those that came before it. */
static void AddCause(std::string& sCauses, std::string_view cause)
{
    sCauses.append(sCauses.empty() ? "" : "; ").append(cause);
}

/** @brief Tell what the clock on the wall shows some time after another time, with the same difference from UTC. */
static LocalTime AddTime(const LocalTime& time, std::chrono::nanoseconds added)
{
    using namespace std::chrono;

    const sys_days startDay{year{time.iYear} / time.iMonth / time.iDay};
    const sys_time<milliseconds> sum = startDay + hours{time.iHour} + minutes{time.iMinute} + seconds{time.iSecond} + milliseconds{time.iMillisecond} + round<milliseconds>(added);
    const sys_days day = floor<days>(sum);
    const year_month_day date{day};
    const hh_mm_ss clock{sum - day};
    return {.iYear = static_cast<int>(date.year()),
            .iMonth = static_cast<int>(static_cast<unsigned int>(date.month())),
            .iDay = static_cast<int>(static_cast<unsigned int>(date.day())),
            .iHour = static_cast<int>(clock.hours().count()),
            .iMinute = static_cast<int>(clock.minutes().count()),
            .iSecond = static_cast<int>(clock.seconds().count()),
            .iUtcOffsetMinutes = time.iUtcOffsetMinutes,
            .iMillisecond = static_cast<int>(clock.subseconds().count())};
}

/** @brief Tell whether the disk has space for another set, and tell a person when it has not. */
static bool CheckFreeSpace(const ICaptureStore& store, CCameraNoticeBoard& notices)
{
    const uint64_t availableBytes = store.GetAvailableBytes();
    if (availableBytes >= CSetCapture::MINIMUM_FREE_BYTES)
    {
        return true;
    }

    notices.Show(DiskSpaceLow{.availableBytes = availableBytes}, std::format("less than {} bytes", CSetCapture::MINIMUM_FREE_BYTES));
    return false;
}

namespace
{
/**
 * @brief A camera that captures in a set.
 */
struct SetCamera
{
    CCheckedCamera& camera;           ///< The camera
    SetShot& shot;                    ///< What the set has of it
    bool bWaiting = false;            ///< It captures when the signal comes
    std::optional<std::string> clock; ///< Name of the clock that it follows, or nothing when it follows none
    std::optional<CameraFrame> frame; ///< Its image, from the arrival until it is saved
    std::string sCause;               ///< Why its image did not arrive, or empty
};

/**
 * @brief One set on its way from the signal to the disk, with the only cameras that can capture it.
 */
class CSetInProgress final
{
public:
    /**
     * @param ports What capturing a set uses outside the program.
     * @param notices Gets the problems that a person has to know.
     * @param number Number of the set.
     * @param members Every checked camera.
     * @param cameras Those of them that are not missing, in the same order; all must outlive this object.
     */
    CSetInProgress(const SetCapturePorts& ports, CCameraNoticeBoard& notices, size_t number, std::span<const SetMember> members, std::span<CCheckedCamera* const> cameras)
        : m_ports{ports},
          m_notices{notices},
          m_set{.number = number}
    {
        for (const SetMember& member : members)
        {
            m_set.shots.push_back({.camera = member.camera, .missing = member.missing});
        }

        // After all shots, which do not move any more.
        auto camera = cameras.begin();
        for (SetShot& shot : m_set.shots)
        {
            if (!shot.missing)
            {
                m_cameras.push_back({.camera = **camera++, .shot = shot});
            }
        }
    }

    CSetInProgress(const CSetInProgress&) = delete;
    CSetInProgress& operator=(const CSetInProgress&) = delete;
    CSetInProgress(CSetInProgress&&) = delete;
    CSetInProgress& operator=(CSetInProgress&&) = delete;
    ~CSetInProgress() = default;

    /**
     * @brief Let the cameras capture together, save and record their images and tell a person what did not work.
     * @param portIds Ports of the cameras, in the order of their signals.
     * @param folder Full path of the folder of the set.
     * @return The set, or nothing when no image was saved.
     */
    [[nodiscard]] std::optional<SyncSet> Capture(std::span<const std::string> portIds, const std::filesystem::path& folder)
    {
        DoSideBySide(&CSetInProgress::WaitForSignal);
        if (std::ranges::any_of(m_cameras, &SetCamera::bWaiting))
        {
            if (const std::optional<std::chrono::steady_clock::time_point> sentAt = SendSignals(portIds))
            {
                ReceiveImages(*sentAt);
            }
        }

        if (std::ranges::none_of(m_cameras, [](const SetCamera& camera) { return camera.frame.has_value(); }))
        {
            m_notices.Show(SetNotCaptured{}, DescribeNotArrived());
            return std::nullopt;
        }

        DescribeShots();
        SaveImages(folder);
        const size_t savedCount = sets::CountSaved(m_set);
        if (savedCount > 0)
        {
            Record(folder, savedCount);
        }
        ShowProblems(savedCount);
        return savedCount > 0 ? std::optional{m_set} : std::nullopt;
    }

    /**
     * @brief Let every camera send images again, also one that did not wait for the signal, because it may have stopped before it refused.
     */
    void ResumeImages()
    {
        DoSideBySide(&CSetInProgress::Resume);
    }

    /**
     * @brief Tell whether an image of the set is on the disk, also when an exception kept the set from being complete.
     */
    [[nodiscard]] bool HasSavedImage() const noexcept
    {
        return std::ranges::any_of(m_set.shots, [](const SetShot& shot) { return !shot.image.empty(); });
    }

private:
    /** @brief Do something with every camera at the same time, each in a thread of its own, and wait for the last one. */
    void DoSideBySide(void (*fnTask)(SetCamera& camera))
    {
        std::vector<std::future<void>> tasks;
        for (SetCamera& camera : m_cameras)
        {
            tasks.push_back(std::async(std::launch::async, fnTask, std::ref(camera)));
        }

        std::vector<std::function<void()>> ends;
        for (std::future<void>& task : tasks)
        {
            ends.push_back([&task] { task.get(); });
        }
        DoAll(m_ports.logger, ends);
    }

    /** @brief Let a camera capture only when a signal comes, and see which clock it follows then. */
    static void WaitForSignal(SetCamera& camera)
    {
        if (const std::expected<void, CameraError> waiting = camera.camera.Shoot(ShootingMode::OnSignal); !waiting)
        {
            camera.sCause = waiting.error().sCause;
            return;
        }

        camera.bWaiting = true;
        camera.clock = camera.camera.ReadClock();
    }

    /** @brief Let a camera send images one after the other. */
    static void Resume(SetCamera& camera)
    {
        // No person is told here when this does not work, because CCameraWatch finds out that no images come.
        static_cast<void>(camera.camera.Shoot(ShootingMode::Continuous));
    }

    /** @brief Send the signals and tell when the first one was sent, or nothing when none was. */
    [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> SendSignals(std::span<const std::string> portIds)
    {
        std::optional<std::chrono::steady_clock::time_point> firstSentAt;
        const std::expected<void, CameraError> sent = m_ports.network.SendSignals(portIds, [this, &firstSentAt](std::chrono::steady_clock::time_point sentAt) {
            // The first signal waits for the end of this function, so it does nothing else. It must not use the network at all.
            firstSentAt = sentAt;
            m_set.requestedAt = m_ports.clock.Now();
            LogEvent(m_ports.logger, LogLevel::Info, "set_requested", {GetNumberField()});
        });
        if (!sent)
        {
            m_sSignalCause = sent.error().sCause;
        }

        return firstSentAt;
    }

    /** @brief Take the images that arrive until the time for all of them together is over. */
    void ReceiveImages(std::chrono::steady_clock::time_point sentAt)
    {
        std::chrono::nanoseconds waited{0};
        for (SetCamera& camera : m_cameras)
        {
            if (!camera.bWaiting)
            {
                continue;
            }

            // An image that arrived while this waited for another one is still taken when no time is left.
            const std::chrono::milliseconds timeout = std::max(std::chrono::floor<std::chrono::milliseconds>(CSetCapture::IMAGE_TIMEOUT - waited), std::chrono::milliseconds{0});
            std::expected<CameraFrame, CameraError> frame = camera.camera.WaitForImage(timeout);
            if (!frame)
            {
                camera.sCause = frame.error().sCause;
                // An image that did not arrive has taken all the time that it was given. One that arrived broken ended the
                // wait early, and only the clock tells how much time is left for the others, which may still be on their way.
                waited = frame.error().kind == CameraErrorKind::TimedOut ? waited + timeout : std::max(waited, std::chrono::steady_clock::now() - sentAt);
                continue;
            }

            const std::chrono::nanoseconds arrivalTime = frame->receivedAt - sentAt;
            waited = std::max(waited, arrivalTime);
            camera.frame = std::move(*frame);
            LogEvent(m_ports.logger, LogLevel::Info, "set_image_received",
                     {GetNumberField(), {.key = "camera", .sValue = GetCameraName(camera.shot.camera)}, {.key = "received_at", .sValue = sets::FormatTime(AddTime(m_set.requestedAt, arrivalTime))}});
        }
    }

    /** @brief Tell what the set has of each camera before its image is saved. */
    void DescribeShots()
    {
        std::vector<std::optional<std::string>> clocks;
        for (const SetCamera& camera : m_cameras)
        {
            // A clock that only cameras without an image follow gets no number.
            clocks.push_back(camera.frame ? camera.clock : std::nullopt);
        }

        const std::vector<std::optional<int>> clockNumbers = sets::NumberClocks(clocks);
        for (size_t i = 0; i < m_cameras.size(); ++i)
        {
            const SetCamera& camera = m_cameras[i];
            if (!camera.frame)
            {
                camera.shot.missing = MissingReason::NoImage;
                continue;
            }

            const CameraSettings& settings = camera.camera.GetSettings();
            camera.shot.clockNumber = clockNumbers[i];
            camera.shot.cameraTimeNs = clockNumbers[i].transform([&camera](int) { return camera.frame->cameraTimeNs; });
            camera.shot.exposureMs = settings.exposure.value;
            camera.shot.gainDb = settings.gain.value;
        }
    }

    /** @brief Save the images that arrived. */
    void SaveImages(const std::filesystem::path& folder)
    {
        for (SetCamera& camera : m_cameras)
        {
            // Taken from the camera, so that the image goes away as soon as it is saved. All together they are large.
            const std::optional<CameraFrame> frame = std::exchange(camera.frame, std::nullopt);
            if (!frame)
            {
                continue;
            }

            const CameraDescriptor& names = camera.shot.camera;
            const std::expected<std::filesystem::path, StorageFailure> file = m_ports.store.Save(folder / GetCameraName(names), names.sSerialNumber, m_set.number, frame->image);
            if (file)
            {
                camera.shot.image = *file;
            }
            else
            {
                camera.shot.missing = MissingReason::NotSaved;
                AddStorageFailure(file.error());
            }
        }
    }

    /** @brief Add the set, of which an image was saved, to the record of the folder and to the log. */
    void Record(const std::filesystem::path& folder, size_t savedCount)
    {
        if (const std::expected<void, StorageFailure> recorded = m_ports.records.Append(folder, m_set); !recorded)
        {
            AddStorageFailure(recorded.error());
        }

        LogEvent(m_ports.logger, LogLevel::Info, "set_saved",
                 {GetNumberField(), {.key = "saved_count", .sValue = std::to_string(savedCount)}, {.key = "folder", .sValue = folder.string()}});
    }

    /** @brief Tell a person which images did not arrive and that something could not be saved. */
    void ShowProblems(size_t savedCount)
    {
        std::vector<std::string> cameraNames;
        for (const SetShot& shot : m_set.shots)
        {
            if (shot.missing == MissingReason::NoImage)
            {
                cameraNames.push_back(GetCameraName(shot.camera));
            }
        }

        if (!cameraNames.empty())
        {
            m_notices.Show(SetImageNotArrived{.setNumber = m_set.number, .cameraNames = std::move(cameraNames), .savedCount = savedCount}, DescribeNotArrived());
        }

        // Last, because only the last notice stays visible and this one is worse: the next sets will not be saved either.
        if (m_storageFailure)
        {
            m_notices.Show(SetNotSaved{.setNumber = m_set.number, .folder = m_storageFailure->folder}, m_storageFailure->sCause);
        }
    }

    /** @brief Tell for the log why images did not arrive. */
    [[nodiscard]] std::string DescribeNotArrived() const
    {
        std::string sCauses = m_sSignalCause;
        for (const SetCamera& camera : m_cameras)
        {
            if (!camera.sCause.empty())
            {
                AddCause(sCauses, GetCameraName(camera.shot.camera) + ": " + camera.sCause);
            }
        }

        return sCauses;
    }

    /** @brief Remember that something could not be written, where a person gets to know the folder of the first failure and the log every cause. */
    void AddStorageFailure(const StorageFailure& failure)
    {
        if (!m_storageFailure)
        {
            m_storageFailure = {.folder = failure.folder};
        }

        AddCause(m_storageFailure->sCause, failure.sCause);
    }

    [[nodiscard]] LogField GetNumberField() const
    {
        return {.key = "set", .sValue = std::to_string(m_set.number)};
    }

    const SetCapturePorts& m_ports;
    CCameraNoticeBoard& m_notices;
    SyncSet m_set;
    std::vector<SetCamera> m_cameras;               // Of the cameras that are not missing from the start, with references into m_set.
    std::string m_sSignalCause;                     // Why a port sent no signal, or empty.
    std::optional<StorageFailure> m_storageFailure; // With all causes.
};
} // namespace

CSetCapture::CSetCapture(CCameraRoster& roster, CCameraNoticeBoard& notices, ISetListObserver& observer, const SetCapturePorts& ports)
    : m_roster{roster},
      m_notices{notices},
      m_observer{observer},
      m_ports{ports}
{
}

bool CSetCapture::Request()
{
    const std::scoped_lock lock{m_mutex};
    std::optional<SetParty> party = m_roster.BeginSet();
    if (!party)
    {
        return false;
    }

    RequestedSet requested{.party = std::move(*party), .number = 1};
    if (m_folder && m_folder->checkRevision == requested.party.checkRevision)
    {
        requested.number = m_folder->nextNumber;
        requested.folder = m_folder->path;
    }

    m_requested = std::move(requested);
    m_observer.OnCaptureChanged(m_requested->number);
    return true;
}

void CSetCapture::Run(std::chrono::steady_clock::time_point now)
{
    const std::chrono::steady_clock::duration clockOffset = now - std::chrono::steady_clock::now();
    const std::optional<RequestedSet> requested = TakeRequested();
    if (!requested)
    {
        return;
    }

    DoAll(m_ports.logger, {
                              // Gives no cameras when the program ends and has disconnected them already.
                              [&] { static_cast<void>(m_roster.UseSet([&](std::span<CCheckedCamera* const> cameras) { Capture(*requested, cameras); })); },
                              [&] { End(std::chrono::steady_clock::now() + clockOffset); },
                          });
}

std::optional<CSetCapture::RequestedSet> CSetCapture::TakeRequested()
{
    const std::scoped_lock lock{m_mutex};
    return std::exchange(m_requested, std::nullopt);
}

void CSetCapture::Capture(const RequestedSet& requested, std::span<CCheckedCamera* const> cameras)
{
    if (!CheckFreeSpace(m_ports.store, m_notices))
    {
        return;
    }

    const std::optional<std::filesystem::path> folder = PrepareFolder(requested);
    if (!folder)
    {
        return;
    }

    CSetInProgress inProgress{m_ports, m_notices, requested.number, requested.party.members, cameras};
    std::optional<SyncSet> set;
    DoAll(m_ports.logger, {
                              [&] { set = inProgress.Capture(requested.party.portIds, *folder); },
                              [&] { inProgress.ResumeImages(); },
                              [&] {
                                  if (inProgress.HasSavedImage())
                                  {
                                      const std::scoped_lock lock{m_mutex};
                                      m_folder->nextNumber = requested.number + 1;
                                  }
                              },
                              [&] {
                                  if (set)
                                  {
                                      m_observer.OnSetAdded(*set);
                                  }
                              },
                          });
}

std::optional<std::filesystem::path> CSetCapture::PrepareFolder(const RequestedSet& requested)
{
    if (!requested.folder.empty())
    {
        return requested.folder;
    }

    std::vector<std::string> cameraNames;
    for (const SetMember& member : requested.party.members)
    {
        cameraNames.push_back(GetCameraName(member.camera));
    }

    const std::expected<std::filesystem::path, StorageFailure> folder = m_ports.store.CreateSetFolder(m_ports.clock.Now(), cameraNames);
    if (!folder)
    {
        m_notices.Show(SetNotSaved{.setNumber = requested.number, .folder = folder.error().folder}, folder.error().sCause);
        return std::nullopt;
    }

    {
        const std::scoped_lock lock{m_mutex};
        m_folder = SetFolder{.path = *folder, .checkRevision = requested.party.checkRevision, .nextNumber = requested.number};
    }
    m_observer.OnSetsCleared(*folder);
    return *folder;
}

void CSetCapture::End(std::chrono::steady_clock::time_point now)
{
    const std::scoped_lock lock{m_mutex};
    m_roster.EndSet(now);
    m_observer.OnCaptureChanged(std::nullopt);
}
