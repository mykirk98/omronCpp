#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"
#include "FrameFeed.h"
#include "ILiveCamera.h"

class ICameraSettingsObserver;
class IFrameObserver;
class ILogger;

/**
 * @brief Who a `CCheckedCamera` tells what happens with its camera.
 */
struct CameraObservers
{
    ICameraSettingsObserver& settings; ///< Gets the values each time they were read or sent, and each time the white balance starts or ends to be adjusted
    IFrameObserver& frames;            ///< Gets every image of `ShootingMode::Continuous`
};

/**
 * @brief How far a camera is with adjusting its white balance.
 */
enum class BalanceProgress
{
    Idle,    ///< Nobody started it, or its end was told already
    Running, ///< The camera still adjusts it
    Done,    ///< The camera just ended on its own
    TimedOut ///< The camera was not known to be done in time and was just told to give up, if it answered
};

/**
 * @brief What a camera did not get again after its connection was lost.
 */
struct NotResent
{
    std::vector<CameraSetting> settings; ///< Settings that it did not take, which a person gets to know
    CameraSettings used;                 ///< Values that it told last, which are still those from before the loss when it has not answered since
    bool bClockSync = false;             ///< It does not match its clock to those of others again, or did not answer about it, which only the log tells
};

/**
 * @brief A camera that a person checked in the list, also while its connection is lost, with the values it had before the program changed them. One thread at a time may use it, except for what `GetFeed` gives.
 */
class CCheckedCamera final
{
public:
    static constexpr std::chrono::seconds BALANCE_TIMEOUT{120}; ///< Longest time that the camera may take to adjust its white balance
    static constexpr std::chrono::seconds LATE_LOSS_TIME{2};    ///< Time in which an image that arrives can still show that one from before a lower frame rate got lost, because the next one comes after more than a second when there is one per second

    /**
     * @brief Take over a camera that was just connected and remember its values, without changing any.
     * @param camera Names of the camera.
     * @param pCamera Connection to the camera, which ends when this fails.
     * @param observers Get the first values at once; they must outlive this object and a connection that `Detach` gives away.
     * @param logger Gets a line for each value of the camera that changes; must outlive this object.
     * @return The camera, or why its values could not be read.
     */
    [[nodiscard]] static std::expected<std::unique_ptr<CCheckedCamera>, CameraError> Create(const CameraDescriptor& camera, std::unique_ptr<ILiveCamera> pCamera, const CameraObservers& observers, ILogger& logger);

    /**
     * @brief Tell which camera this is.
     * @return Names of the camera.
     */
    [[nodiscard]] const CameraDescriptor& GetCamera() const noexcept;

    /**
     * @brief Tell what images the camera sends.
     * @return Format that the camera had when it was connected last, also while the connection is lost.
     */
    [[nodiscard]] const CameraFormat& GetFormat() const noexcept;

    /**
     * @brief Tell what values the camera uses.
     * @return Values and ranges as the camera told them last, also while the connection is lost.
     */
    [[nodiscard]] const CameraSettings& GetSettings() const noexcept;

    /**
     * @brief Get the images that the camera sends while it shoots `Continuous`.
     * @return Images of all connections of this object, which several threads may use at once.
     */
    [[nodiscard]] const CFrameFeed& GetFeed() const noexcept;

    /**
     * @brief Send a value to the camera, then read all settings again, because others may change with it.
     * @param setting Setting to change; those of the white balance only for a camera that has one.
     * @param value New value in the unit of the setting.
     * @param by Who wants the change; `Restore` keeps a frame rate that `ChangedBy::User` changed.
     * @return Nothing, or why the camera did not take the value or did not answer, after which `GetSettings` still tells what it uses.
     */
    [[nodiscard]] std::expected<void, CameraError> Change(CameraSetting setting, double value, ChangedBy by);

    /**
     * @brief Set when the camera captures, on behalf of the program. `OnRequest` first ends a running adjustment of the white balance, while `OnSignal` lets it go on.
     * @param mode `Continuous` to fill `GetFeed`, `OnRequest` to use `RequestImage`, or `OnSignal` to capture together with other cameras.
     * @return Nothing, or why the camera does not capture that way or did not answer.
     */
    [[nodiscard]] std::expected<void, CameraError> Shoot(ShootingMode mode);

    /**
     * @brief Let the camera match its clock to those of others, on behalf of the program, unless it did that already when it was connected.
     * @return Nothing, or why the camera could not be told, in which case `Restore` still ends it if the camera may have begun without an answer.
     */
    [[nodiscard]] std::expected<void, CameraError> SyncClock();

    /**
     * @brief Ask the camera which clock it follows, which it can change on its own at any time.
     * @return Name of the clock, equal for all cameras that follow it, or nothing when the camera follows none yet, does not match its clock or does not tell.
     */
    [[nodiscard]] std::optional<std::string> ReadClock();

    /**
     * @brief Ask a camera that shoots `OnRequest` for one image and drop every image that came before.
     * @return Nothing, or why the camera could not be asked.
     */
    [[nodiscard]] std::expected<void, CameraError> RequestImage();

    /**
     * @brief Wait for the image that `RequestImage` asked for or that a signal let the camera capture, which `GetFeed` does not get.
     * @param timeout Longest time to wait, after which the error is `TimedOut`.
     * @return The image, or why there is none.
     */
    [[nodiscard]] std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout);

    /**
     * @brief Let a color camera adjust its white balance once, unless it is doing that already, without waiting for the end.
     * @param now Time from which `BALANCE_TIMEOUT` counts.
     * @return Nothing, or why the camera did not start.
     */
    [[nodiscard]] std::expected<void, CameraError> StartBalance(std::chrono::steady_clock::time_point now);

    /**
     * @brief See how far the white balance is, and end the adjustment when the camera is done or too late.
     * @param now Time of this call.
     * @return Progress, in which `Done` comes once and with the new values in `GetSettings`, and `TimedOut` once and with those that could be read.
     */
    [[nodiscard]] BalanceProgress PollBalance(std::chrono::steady_clock::time_point now);

    /**
     * @brief Let the camera give up adjusting its white balance and keep what it found so far. Does nothing when it is not adjusting.
     * @return Nothing, or why the camera did not stop or its new values could not be read, in which case the adjustment goes on and this can be tried again.
     */
    [[nodiscard]] std::expected<void, CameraError> StopBalance();

    /**
     * @brief Count the images that the camera sent but the computer did not receive whole.
     * @return Number since `ResetLostCount` or the last connection, whichever came later, or the last known number when it cannot be read.
     */
    [[nodiscard]] uint64_t ReadLostCount();

    /**
     * @brief Let `ReadLostCount` count from zero again, without the images that only turn out to be lost within `LATE_LOSS_TIME`.
     * @param now Time from which `LATE_LOSS_TIME` counts, which is when the caller began to lower the frame rate and not when the camera had taken it.
     */
    void ResetLostCount(std::chrono::steady_clock::time_point now);

    /**
     * @brief Give the camera back what the program changed before it is disconnected: when it captures, the keys of a signal if it was ever told to shoot `OnSignal`, whether it matches its clock, and the frame rate unless a person changed that too. A camera that stops answering gets nothing more.
     * @return `false` when anything could not be given back, as always while the connection is lost.
     */
    [[nodiscard]] bool Restore();

    /**
     * @brief Give up the connection because no images come any more, but keep the values for `Reattach`.
     * @return The lost connection, which can take seconds to destroy and may outlive this object. Before `Reattach`, only `Restore` and the functions that begin with `Get` may be called.
     */
    [[nodiscard]] std::unique_ptr<ILiveCamera> Detach();

    /**
     * @brief Go on with a new connection to the same camera: send the values from before the loss again, let it match its clock, shoot `Continuous` and count lost images from zero. What `Restore` gives back stays as it was.
     * @param pCamera New connection to the camera.
     * @return What the camera did not get again, which is all that was left when it stopped answering.
     */
    [[nodiscard]] NotResent Reattach(std::unique_ptr<ILiveCamera> pCamera);

private:
    /** @brief What the program reads from the camera and may change. */
    struct Values
    {
        ShootingSetup shooting;  ///< When the camera captures
        bool bClockSync = false; ///< Whether it matches its clock to those of others
        CameraSettings settings; ///< Values that a person can change too
    };

    /** @brief An adjustment of the white balance that has not ended. */
    struct Balance
    {
        std::chrono::steady_clock::time_point startedAt; ///< Time that the camera was told to start
        WhiteBalance before;                             ///< Values at that time
    };

    CCheckedCamera(CameraDescriptor camera, std::unique_ptr<ILiveCamera> pCamera, const CameraObservers& observers, ILogger& logger, Values values);

    /** @brief Send a value and remember it as the one that the camera uses, until the settings are read again. */
    [[nodiscard]] std::expected<void, CameraError> Write(CameraSetting setting, double value, ChangedBy by);

    /** @brief Send a value that the camera had before on behalf of the program, and log it. */
    [[nodiscard]] std::expected<void, CameraError> WriteBack(CameraSetting setting, double value);

    /** @brief Send the values from before a loss to the new connection, let the camera match its clock, shoot `Continuous` and tell what the camera did not get. */
    [[nodiscard]] NotResent SendAgain(const CameraSettings& wanted);

    /** @brief See whether the camera that came back still matches its clock, and let it do so if not. */
    [[nodiscard]] std::expected<void, CameraError> SyncClockAgain();

    /** @brief Let the camera match its clock to those of others or not on behalf of the program, and log it. */
    [[nodiscard]] std::expected<void, CameraError> WriteClockSync(bool bOn);

    /** @brief Let the camera capture as it did before the program changed that. */
    [[nodiscard]] std::expected<void, CameraError> RestoreShooting();

    /** @brief End the matching of the clock if the program began it. */
    [[nodiscard]] std::expected<void, CameraError> RestoreClockSync();

    /** @brief Give the camera its first frame rate back if the program changed it and no person did after that. */
    [[nodiscard]] std::expected<void, CameraError> RestoreFrameRate();

    /** @brief Make sure that the camera does not adjust its white balance. */
    [[nodiscard]] std::expected<void, CameraError> StopAdjusting();

    /** @brief End the adjustment of the white balance for the observer and log what it changed. Takes a copy, because the values can be those in `m_balance`. */
    void EndBalance(WhiteBalance before);

    /** @brief Log that a setting has another value than before, if it has. */
    void LogSetting(CameraSetting setting, double before, ChangedBy by);

    /** @brief Log that the camera captures at other times than before, if it does. */
    void LogShooting(const ShootingSetup& before);

    /** @brief Log that something changed, if it did. */
    void LogChange(std::string_view name, const std::string& sFrom, const std::string& sTo, ChangedBy by);

    /** @brief Tell the observer the values and whether the camera adjusts its white balance. */
    void Notify();

    const CameraDescriptor m_camera;
    const CameraObservers m_observers;
    ILogger& m_logger;
    // The connection puts images in here from a thread of the camera, and after Detach it can outlive this object.
    const std::shared_ptr<CFrameFeed> m_pFeed = std::make_shared<CFrameFeed>();
    CameraFormat m_format;
    const Values m_initial;                        // Read before the program changed anything.
    Values m_current;                              // Read last.
    std::optional<ChangedBy> m_frameRateChangedBy; // Nothing while the camera has its initial frame rate. A person counts more than the program.
    std::optional<Balance> m_balance;              // Nothing unless a person waits for the white balance.
    bool m_bMayAdjustBalance = false;              // The camera itself, until it answers that it does not. True also when nobody waits any more.
    bool m_bMaySyncClock = m_current.bClockSync;   // The camera itself, until it answers that it does not.
    bool m_bMayHaveSignalKeys = false;             // The camera itself, from the first try to shoot OnSignal on, which may have given it some of them also when it failed.
    uint64_t m_lostCount = 0;                      // Since the camera was connected, as read last.
    uint64_t m_lostCountAtReset = 0;
    // Nothing before the first reset. What shows within LATE_LOSS_TIME after it is part of m_lostCountAtReset.
    std::optional<std::chrono::steady_clock::time_point> m_lostCountResetAt;
    std::unique_ptr<ILiveCamera> m_pCamera; // Null while the connection is lost.
};
