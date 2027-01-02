#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"
#include "ILiveCamera.h"

/**
 * @brief What a connected camera can be told besides reading and writing a setting.
 */
enum class CameraTask
{
    StartWhiteBalance,     ///< `ILiveCamera::StartWhiteBalance`
    IsWhiteBalanceRunning, ///< `ILiveCamera::IsWhiteBalanceRunning`
    StopWhiteBalance,      ///< `ILiveCamera::StopWhiteBalance`
    ReadShooting,          ///< `ILiveCamera::ReadShooting`
    RestoreShooting,       ///< `ILiveCamera::RestoreShooting`
    ReadClockSync,         ///< `ILiveCamera::ReadClockSync`
    WriteClockSync,        ///< `ILiveCamera::WriteClockSync`, whether it is to be on or off
    ReadClock,             ///< `ILiveCamera::ReadClock`
    Shoot,                 ///< `ILiveCamera::Shoot`
    RequestImage,          ///< `ILiveCamera::RequestImage`
    ReadLostFrameCount     ///< `ILiveCamera::ReadLostFrameCount`
};

/**
 * @brief How a camera in memory answers a signal from its port.
 */
struct SignalAnswer
{
    std::chrono::nanoseconds lateness{0};       ///< Time that it starts its exposure after the other cameras of the port, which shows only in `CameraFrame::cameraTimeNs`
    std::chrono::milliseconds arrivalTime{100}; ///< Time from the first signal until the computer has the image, which shows only in `CameraFrame::receivedAt`; nobody really waits for it
    cv::Size imageSize{8, 8};                   ///< Size of the image, whatever the format of the camera says, so that tests are quick
    std::expected<void, CameraError> result{};  ///< Nothing when the program can use the image, or why not, which `ILiveCamera::WaitForImage` then tells at once, as for an image that cannot be converted
};

/**
 * @brief A camera in memory, whose values stay when it is disconnected, and which sends images only when the test wants it. `Open` gives the `ILiveCamera`, which this object must outlive; several threads may use both at once.
 */
class CFakeLiveCamera final
{
public:
    /**
     * @brief Gives the image for a request or tells why there is none; it may also wait, request a stop or throw.
     */
    using ImageAnswer = std::function<std::expected<CameraFrame, CameraError>(size_t number)>;

    /**
     * @param camera Names of the camera.
     * @param format Format of the images; the camera has a white balance when the pixels are `PixelKind::Bayer8`.
     * @param onCall Gets every line of `GetCalls` as it is written, on the thread of the call.
     */
    CFakeLiveCamera(CameraDescriptor camera, CameraFormat format, std::function<void(const std::string& sCall)> onCall = {});

    /**
     * @brief Set the format that the camera has from the next connection on.
     * @param format Format, such as one with `PixelKind::Other`, which the program cannot show.
     */
    void SetFormat(CameraFormat format);

    /**
     * @brief Set whether another program uses the camera, which a search then tells and which keeps this program from connecting.
     * @param bInUse Whether it does.
     */
    void SetInUse(bool bInUse);

    /**
     * @brief Set whether the camera answers, as if its cable were out when it does not.
     * @param bResponding Whether it does; if not, connecting and every function of the connection end at once with `TimedOut`, and only `SendFrame` still works.
     */
    void SetResponding(bool bResponding);

    /**
     * @brief Set whether connecting works from now on.
     * @param result Nothing when it works, or why it does not.
     */
    void SetOpenResult(std::expected<void, CameraError> result);

    /**
     * @brief Set how long connecting takes, so that a shorter time limit ends with `TimedOut`.
     * @param openTime Time that connecting takes from now on, 0 at first; nobody really waits for it.
     */
    void SetOpenTime(std::chrono::milliseconds openTime);

    /**
     * @brief Run code in the middle of every try to connect, such as code that waits, requests a stop or throws.
     * @param onOpen Gets the stop token on the thread that connects, before the token is checked.
     */
    void SetOnOpen(std::function<void(const std::stop_token& stopToken)> onOpen);

    /**
     * @brief Run code at the end of every try to connect, such as code that requests a stop which comes too late for it.
     * @param onOpened Runs on the thread that connects, after the result is decided.
     */
    void SetOnOpened(std::function<void()> onOpened);

    /**
     * @brief Run code in the middle of every disconnection, after the last image and while `IsConnected` is still true.
     * @param onDisconnect Runs on the thread that disconnects; it may wait but not throw, because it runs in a destructor.
     */
    void SetOnDisconnect(std::function<void()> onDisconnect);

    /**
     * @brief Run code in the middle of every `ILiveCamera::Write`, such as code that waits or throws.
     * @param onWrite Gets the setting and the value on the thread that writes, before the camera takes or refuses the value.
     */
    void SetOnWrite(std::function<void(CameraSetting setting, double value)> onWrite);

    /**
     * @brief Run code in the middle of every `ILiveCamera::Shoot`, such as code that waits, throws or calls `SetTaskResult` for this call.
     * @param onShoot Gets the mode on the thread that calls, before the camera changes to it or refuses.
     */
    void SetOnShoot(std::function<void(ShootingMode mode)> onShoot);

    /**
     * @brief Set whether a setting can be read from now on.
     * @param setting Setting that it is about.
     * @param result Nothing when it can, or why not.
     */
    void SetReadResult(CameraSetting setting, std::expected<void, CameraError> result);

    /**
     * @brief Set whether the camera takes a value for a setting from now on.
     * @param setting Setting that it is about.
     * @param result Nothing when it takes every value within the range, or why it takes none, in which case the value stays as it is.
     */
    void SetWriteResult(CameraSetting setting, std::expected<void, CameraError> result);

    /**
     * @brief Set whether something else works from now on.
     * @param task What it is about.
     * @param result Nothing when it works, or why it does not, in which case it changes nothing.
     */
    void SetTaskResult(CameraTask task, std::expected<void, CameraError> result);

    /**
     * @brief Set the value and the range of a setting, as if the camera had changed them on its own.
     * @param setting Setting to change.
     * @param value New value with its range.
     */
    void SetValue(CameraSetting setting, const SettingValue& value);

    /**
     * @brief Let a setting change each time another one is written.
     * @param written Setting that is written; it has one follower, and the last one set counts.
     * @param follower Setting that changes with it, or `written` itself for a camera that uses other values than it gets.
     * @param getValue Gives the new value and range of the follower for the value that was written; it must neither wait nor use this object.
     */
    void SetFollower(CameraSetting written, CameraSetting follower, std::function<SettingValue(double writtenValue)> getValue);

    /**
     * @brief Set how the camera is set to capture, as another program could have left it.
     * @param setup Setup that the camera has now.
     */
    void SetShooting(ShootingSetup setup);

    /**
     * @brief Set whether the camera matches its clock to those of others, as another program could have left it or as it is after the camera was without power.
     * @param bOn Whether it does, which it does not at first.
     */
    void SetClockSync(bool bOn);

    /**
     * @brief Set which clock the camera follows while it matches its clock to those of others.
     * @param clock Name of the clock, the same for cameras that follow the same one, or nothing while the camera has not found one, as at first.
     */
    void SetClock(std::optional<std::string> clock);

    /**
     * @brief Set how the camera ends to adjust its white balance, which it does the first time that it is asked whether it is running.
     * @param red Value of red after that.
     * @param blue Value of blue after that.
     */
    void SetBalanced(double red, double blue);

    /**
     * @brief Set whether the camera ever ends to adjust its white balance without being stopped.
     * @param bEnds Whether it does, as at first.
     */
    void SetBalanceEnds(bool bEnds);

    /**
     * @brief Set how many images the computer did not receive whole.
     * @param lostCount Number of images since the camera was connected; the next connection starts again from 0.
     */
    void SetLostFrameCount(uint64_t lostCount);

    /**
     * @brief Set what the camera does for each image that it is asked for.
     * @param answer Gets the number of the request since the camera began to shoot `OnRequest`, from 1, on the thread that waits for the image.
     */
    void SetAnswer(ImageAnswer answer);

    /**
     * @brief Set what the camera does for each signal that comes while it shoots `OnSignal`.
     * @param answer How it answers, or nothing when it sends no image, in which case `ILiveCamera::WaitForImage` ends at once with `TimedOut` whatever its time limit is.
     */
    void SetSignalAnswer(std::optional<SignalAnswer> answer);

    /**
     * @brief Get a signal as every camera of a port does in `ICameraNetwork::SendSignals`, and capture an image if the camera is waiting for one.
     * @param sentAt Time of the first signal.
     * @param exposureStartNs Time at which the cameras of the port start their exposure, in ns of their own clock.
     */
    void ReceiveSignal(std::chrono::steady_clock::time_point sentAt, int64_t exposureStartNs);

    /**
     * @brief Send an image now, on this thread, while disconnecting and `Shoot` wait until the program has taken it.
     * @param frame Image with the time at which the computer received it.
     * @return Whether the program got it, which it does while it is connected and the last `Shoot` was `Continuous`, also after `RestoreShooting`.
     */
    bool SendFrame(const CameraFrame& frame);

    /**
     * @brief Tell which camera this is.
     * @return Names of the camera.
     */
    [[nodiscard]] const CameraDescriptor& GetCamera() const noexcept;

    /**
     * @brief Tell whether another program uses the camera.
     */
    [[nodiscard]] bool IsInUse() const;

    /**
     * @brief Tell whether this program is connected to the camera.
     */
    [[nodiscard]] bool IsConnected() const;

    /**
     * @brief Look at the value of a setting without leaving a line in `GetCalls`.
     * @param setting Setting to look at.
     * @return Value and range that the camera has now.
     */
    [[nodiscard]] SettingValue GetValue(CameraSetting setting) const;

    /**
     * @brief Look at how the camera is set to capture without leaving a line in `GetCalls`.
     * @return Setup that the camera has now.
     */
    [[nodiscard]] ShootingSetup GetShooting() const;

    /**
     * @brief Look at the key of a signal that the camera does not tell the program.
     * @return The key, which is 0 at first and after `RestoreShooting` with the keys.
     */
    [[nodiscard]] int64_t GetSignalDeviceKey() const;

    /**
     * @brief Tell whether the camera matches its clock to those of others, without leaving a line in `GetCalls`.
     */
    [[nodiscard]] bool IsClockSyncOn() const;

    /**
     * @brief Tell what the code under test did with the camera so far.
     * @return One line for each call in their order, also for those that failed, such as `Open 30000ms`, `Write Exposure 12.5`, `RestoreShooting On Line0`, `RestoreShooting On Line0 with keys` when it gets back those of a signal too, or `Disconnect`.
     */
    [[nodiscard]] std::vector<std::string> GetCalls() const;

    /**
     * @brief Connect to the camera as `ICameraNetwork::Open` does.
     * @param timeout Longest time to try.
     * @param stopToken Checked once, after the code of `SetOnOpen`.
     * @return The connection, or why there is none. A camera has one connection at a time.
     */
    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(std::chrono::milliseconds timeout, const std::stop_token& stopToken);

private:
    class CConnection;

    /** @brief A setting that changes with another one. */
    struct Follower
    {
        CameraSetting setting = CameraSetting::Exposure;           ///< Setting that changes
        std::function<SettingValue(double writtenValue)> getValue; ///< Gives its new value and range
    };

    /** @brief An image that the camera captured for a signal. It is drawn only when the program takes it, so the camera keeps no pixels. */
    struct SignaledImage
    {
        int64_t cameraTimeNs = 0;                         ///< Time that the camera writes into it
        std::chrono::steady_clock::time_point receivedAt; ///< Time that the computer received it
        cv::Size size;                                    ///< Size in pixels
        std::expected<void, CameraError> result;          ///< Nothing when the program can use it, or why not
    };

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Connect(std::chrono::milliseconds timeout, const std::stop_token& stopToken);
    void Record(const std::string& sCall);

    const CameraDescriptor m_camera;
    const std::function<void(const std::string& sCall)> m_onCall;

    // Held while the program takes an image, so locked before m_mutex when both are needed.
    std::mutex m_deliveryMutex;
    FrameHandler m_onFrame; // Empty unless the camera is connected and shoots Continuous.

    mutable std::mutex m_mutex; // Guards everything below.
    std::vector<std::string> m_calls;
    CameraFormat m_format;
    bool m_bInUse = false;
    bool m_bResponding = true;
    bool m_bConnected = false;
    std::expected<void, CameraError> m_openResult;
    std::chrono::milliseconds m_openTime{0};
    std::function<void(const std::stop_token& stopToken)> m_onOpen;
    std::function<void()> m_onOpened;
    std::function<void()> m_onDisconnect;
    std::function<void(CameraSetting setting, double value)> m_onWrite;
    std::function<void(ShootingMode mode)> m_onShoot;
    std::map<CameraSetting, std::expected<void, CameraError>> m_readResults;
    std::map<CameraSetting, std::expected<void, CameraError>> m_writeResults;
    std::map<CameraTask, std::expected<void, CameraError>> m_taskResults;
    std::map<CameraSetting, SettingValue> m_values;
    std::map<CameraSetting, Follower> m_followers;
    ShootingSetup m_shooting{.sMode = "On", .sSignalSource = "Line0", .signalGroupKey = 3, .signalGroupMask = 4}; // No mode of Shoot leaves the camera like this, so a test sees whether it came back.
    int64_t m_signalDeviceKey = 0;
    std::optional<ShootingMode> m_mode; // Of the last Shoot. Nothing until the first one of a connection.
    bool m_bClockSync = false;
    std::optional<std::string> m_clock; // Told only while m_bClockSync is set.
    bool m_bBalancing = false;
    bool m_bBalanceEnds = true;
    double m_balancedRed = 30.0;
    double m_balancedBlue = 90.0;
    uint64_t m_lostCount = 0;
    ImageAnswer m_answer;
    size_t m_requestCount = 0;
    bool m_bImageRequested = false;
    std::optional<SignalAnswer> m_signalAnswer = SignalAnswer{};
    std::optional<SignaledImage> m_signaledImage;
};
