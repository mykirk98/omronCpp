#include "CameraConnection.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <opencv2/core.hpp>

#include "CameraFailure.h"
#include "CameraValue.h"
#include "GigECamera.h"
#include "GrabbedFrame.h"
#include "ImageProcess.h"
#include "NodeMapUtil.h"
#include "SignalKeys.h"
#include "config.h"

// Names that the camera gives its settings, beside those in `config.h`.
static constexpr const char* WIDTH = "Width";
static constexpr const char* HEIGHT = "Height";
static constexpr const char* PIXEL_FORMAT = "PixelFormat";
static constexpr const char* PAYLOAD_SIZE = "PayloadSize";
static constexpr const char* EXPOSURE_TIME = "ExposureTime";
static constexpr const char* GAIN = "Gain";
static constexpr const char* FRAME_RATE = "AcquisitionFrameRate";
static constexpr const char* BALANCE_RATIO = "BalanceRatio";
static constexpr const char* BALANCE_RATIO_SELECTOR = "BalanceRatioSelector";
static constexpr const char* BALANCE_WHITE_AUTO = "BalanceWhiteAuto";
static constexpr const char* BALANCE_WHITE_AUTO_ONCE = "Once";
static constexpr const char* BALANCE_WHITE_AUTO_OFF = "Off";
static constexpr const char* TRIGGER_SOURCE_ACTION = "Action0";
static constexpr const char* PTP_ENABLE = "PtpEnable";
static constexpr const char* PTP_DATA_SET_LATCH = "PtpDataSetLatch";
static constexpr const char* PTP_STATUS = "PtpStatus";
static constexpr const char* PTP_STATUS_MASTER = "Master";
static constexpr const char* PTP_STATUS_SLAVE = "Slave";
static constexpr const char* PTP_GRANDMASTER_CLOCK_ID = "PtpGrandmasterClockID";

static constexpr double MICROSECONDS_PER_MILLISECOND = 1000.0;
static constexpr double GAIN_STEPS_PER_DB = 10.0;

/**
 * @brief Tell whether the SDK got no answer from the camera.
 * @param exception What the SDK reported
 */
static bool IsUnanswered(const GenICam::GenericException& exception)
{
    if (dynamic_cast<const GenICam::TimeoutException*>(&exception) != nullptr)
    {
        return true;
    }
    const auto* pError = dynamic_cast<const StApi::CStGenTLErrorException*>(&exception);
    // A camera without a cable makes the SDK report a communication error instead of a timeout.
    if (pError != nullptr && (pError->GetError() == STGENTL_NAMESPACE::GC_ERR_IO || pError->GetError() == STGENTL_NAMESPACE::GC_ERR_TIMEOUT))
    {
        return true;
    }

    try
    {
        // An exception that names the setting holds the one of the SDK.
        std::rethrow_if_nested(exception);
    }
    catch (const GenICam::GenericException& cause)
    {
        return IsUnanswered(cause);
    }
    return false;
}

static CameraFailure MakeFailure(const GenICam::GenericException& exception)
{
    return CameraFailure{.kind = IsUnanswered(exception) ? CameraFailureKind::TimedOut : CameraFailureKind::Failed, .sCause = exception.GetDescription()};
}

/**
 * @brief Use the SDK, and turn its exception into a failure.
 * @param action What to do with the SDK
 * @return What `action` returned, or the failure
 */
template <typename Action>
static std::expected<std::invoke_result_t<Action>, CameraFailure> Attempt(Action action)
{
    try
    {
        if constexpr (std::is_void_v<std::invoke_result_t<Action>>)
        {
            action();
            return {};
        }
        else
        {
            return action();
        }
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e));
    }
}

/**
 * @brief Use one setting, and add its name to the exception when that fails, because the SDK does not tell which one it was.
 * @param pszNode Name of the setting
 * @param access What to do with the setting
 * @return What `access` returned
 * @throws GenICam::GenericException when `access` throws one
 */
template <typename Access>
static std::invoke_result_t<Access> UseSetting(const char* pszNode, Access access)
{
    try
    {
        return access();
    }
    catch (const GenICam::GenericException& e)
    {
        std::throw_with_nested(RUNTIME_EXCEPTION("%s: %s", pszNode, e.GetDescription()));
    }
}

/**
 * @brief Write one of several settings, and let the caller go on with the others when the camera rejects it.
 * @param pFirstRejection Gets the exception of the SDK unless it holds that of an earlier setting
 * @param write Writes the setting
 * @throws GenICam::GenericException when the camera does not answer, because then every other setting would cost the time of another timeout
 */
template <typename Write>
static void TryToWrite(std::exception_ptr& pFirstRejection, Write write)
{
    try
    {
        write();
    }
    catch (const GenICam::GenericException& e)
    {
        if (IsUnanswered(e))
        {
            throw;
        }
        if (!pFirstRejection)
        {
            pFirstRejection = std::current_exception();
        }
    }
}

static int64_t ReadInteger(GenApi::INodeMap& nodeMap, const char* pszNode)
{
    return UseSetting(pszNode, [&nodeMap, pszNode] { return GenApi::CIntegerPtr(nodeMap.GetNode(pszNode))->GetValue(); });
}

static void WriteInteger(GenApi::INodeMap& nodeMap, const char* pszNode, int64_t value)
{
    UseSetting(pszNode, [&nodeMap, pszNode, value] { GenApi::CIntegerPtr(nodeMap.GetNode(pszNode))->SetValue(value); });
}

static std::string ReadText(GenApi::INodeMap& nodeMap, const char* pszNode)
{
    return UseSetting(pszNode, [&nodeMap, pszNode] { return std::string{GenApi::CValuePtr(nodeMap.GetNode(pszNode))->ToString().c_str()}; });
}

static bool ReadSwitch(GenApi::INodeMap& nodeMap, const char* pszNode)
{
    return UseSetting(pszNode, [&nodeMap, pszNode] { return GenApi::CBooleanPtr(nodeMap.GetNode(pszNode))->GetValue(); });
}

static PixelClass GetPixelClass(std::string_view sPixelFormat)
{
    static constexpr std::array<std::string_view, 4> BAYER_FORMATS{"BayerRG8", "BayerGR8", "BayerGB8", "BayerBG8"};
    if (sPixelFormat == "Mono8")
    {
        return PixelClass::Mono8;
    }
    return std::ranges::contains(BAYER_FORMATS, sPixelFormat) ? PixelClass::Bayer8 : PixelClass::Other;
}

/**
 * @brief Read which images a camera sends.
 * @param nodeMap Settings of the camera
 * @return Format of the images
 * @throws GenICam::GenericException when a setting cannot be read
 */
static ImageFormat ReadFormat(GenApi::INodeMap& nodeMap)
{
    const std::string sPixelFormat = ReadText(nodeMap, PIXEL_FORMAT);
    return ImageFormat{.iWidth = static_cast<int>(ReadInteger(nodeMap, WIDTH)),
                       .iHeight = static_cast<int>(ReadInteger(nodeMap, HEIGHT)),
                       .pixelClass = GetPixelClass(sPixelFormat),
                       .sPixelFormat = sPixelFormat,
                       .bytesPerFrame = static_cast<size_t>(ReadInteger(nodeMap, PAYLOAD_SIZE))};
}

/**
 * @brief How a camera keeps a number.
 */
struct ValueSetting
{
    const char* pszNode = nullptr;  ///< Name of the setting
    double stepsPerUnit = 1.0;      ///< Number of the camera that stands for 1 in the unit of `CameraValueId`
    const char* pszColor = nullptr; ///< Color to select before the setting is used, or null if it has none
};

static ValueSetting GetValueSetting(CameraValueId id) noexcept
{
    switch (id)
    {
    case CameraValueId::ExposureMs:
        return {.pszNode = EXPOSURE_TIME, .stepsPerUnit = MICROSECONDS_PER_MILLISECOND};
    case CameraValueId::GainDb:
        return {.pszNode = GAIN, .stepsPerUnit = GAIN_STEPS_PER_DB};
    case CameraValueId::FrameRate:
        return {.pszNode = FRAME_RATE};
    case CameraValueId::BalanceRed:
        return {.pszNode = BALANCE_RATIO, .pszColor = "Red"};
    case CameraValueId::BalanceBlue:
        return {.pszNode = BALANCE_RATIO, .pszColor = "Blue"};
    }
    return {};
}

/**
 * @brief Convert an image to 8 bits with 1 channel, or with 3 channels in the order blue, green, red.
 * @param pSource Image that the camera sent
 * @return Copy that does not need the SDK any more
 * @throws GenICam::GenericException when the SDK cannot convert the format of the camera
 */
static cv::Mat ConvertImage(StApi::IStImage* pSource)
{
    const bool bMono = StApi::GetIStPixelFormatInfo(pSource->GetImagePixelFormat())->IsMono();
    StApi::CIStImageBufferPtr pBuffer(StApi::CreateIStImageBuffer());
    CImageProcess::ConvertPixelFormat(pSource, bMono, pBuffer);
    const StApi::IStImage* pImage = pBuffer->GetIStImage();
    // The SDK may fill the end of each row up with bytes that belong to no pixel.
    const cv::Mat view(static_cast<int>(pImage->GetImageHeight()), static_cast<int>(pImage->GetImageWidth()), bMono ? CV_8UC1 : CV_8UC3, pImage->GetImageBuffer(), pImage->GetImageLinePitch());
    return view.clone();
}

namespace
{
using ReceivedFrame = std::expected<GrabbedFrame, CameraFailure>;

/**
 * @brief Way of an image from the thread of the SDK to its receiver, which is a function or a caller that waits. It keeps one image at most.
 */
class CFrameInbox final
{
public:
    /**
     * @brief Accept images from now on.
     * @param onFrame Gets every image, or is empty when the images are for `WaitForFrame`
     */
    void Open(CCameraConnection::FrameHandler onFrame)
    {
        const std::scoped_lock lock{m_mutex};
        m_onFrame = std::move(onFrame);
        m_bOpen = true;
        ++m_changes;
    }

    /**
     * @brief Drop the image that waits and every image that comes before the next `Open`. A running `onFrame` ends first.
     */
    void Close()
    {
        const std::scoped_lock lock{m_mutex};
        m_onFrame = {};
        m_bOpen = false;
        ++m_changes;
        m_waiting.reset();
    }

    /**
     * @brief Drop the image that waits and the one that is being converted, but go on accepting images.
     */
    void DropWaiting()
    {
        const std::scoped_lock lock{m_mutex};
        ++m_changes;
        m_waiting.reset();
    }

    /**
     * @brief Pass an image on to its receiver.
     * @param buffer Buffer of the SDK that holds the image
     * @throws GenICam::GenericException when the image cannot be converted and no caller waits for images
     */
    void Accept(StApi::IStStreamBuffer& buffer)
    {
        const std::chrono::steady_clock::time_point receivedAt = std::chrono::steady_clock::now();
        const uint64_t changes = GetChanges();
        ReceivedFrame frame;
        try
        {
            frame = GrabbedFrame{.image = ConvertImage(buffer.GetIStImage()), .timestampNs = static_cast<int64_t>(buffer.GetIStStreamBufferInfo()->GetTimestampNS()), .receivedAt = receivedAt};
        }
        catch (const GenICam::GenericException& e)
        {
            // Nobody asks for the images of a function one by one, so `CGigECamera` logs why this one is missing.
            if (HasHandler())
            {
                throw;
            }
            frame = std::unexpected(MakeFailure(e));
        }
        Deliver(std::move(frame), changes);
    }

    /**
     * @brief Wait for the next image and take it out.
     * @param timeout Longest time to wait
     * @return The image, or why it cannot be converted, or nothing when none came
     */
    std::optional<ReceivedFrame> WaitForFrame(std::chrono::milliseconds timeout)
    {
        std::unique_lock lock{m_mutex};
        m_arrived.wait_for(lock, timeout, [this] { return m_waiting.has_value(); });
        return std::exchange(m_waiting, std::nullopt);
    }

private:
    uint64_t GetChanges() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_changes;
    }

    bool HasHandler() const
    {
        const std::scoped_lock lock{m_mutex};
        return static_cast<bool>(m_onFrame);
    }

    void Deliver(ReceivedFrame frame, uint64_t changes)
    {
        {
            const std::scoped_lock lock{m_mutex};
            // Converting takes time, in which the capture may have changed or a new image was asked for.
            if (!m_bOpen || changes != m_changes)
            {
                return;
            }
            if (m_onFrame)
            {
                // Called inside the lock, so that `Close` returns only after the last call.
                m_onFrame(frame.value());
                return;
            }
            m_waiting = std::move(frame);
        }
        m_arrived.notify_one();
    }

    mutable std::mutex m_mutex;
    std::condition_variable m_arrived;
    CCameraConnection::FrameHandler m_onFrame;
    bool m_bOpen{false};
    uint64_t m_changes{0}; // Goes up with each `Open`, `Close` and `DropWaiting`, to tell the images from before and after apart
    std::optional<ReceivedFrame> m_waiting;
};

/**
 * @brief Count of the images that did not reach this computer, which it finds as gaps between the numbers of those that came. The SDK has a count too, but it stays at 0 when images get lost on the network.
 */
class CLostFrameCounter final
{
public:
    /**
     * @brief Expect the camera to number its images anew, and keep the count.
     */
    void Restart()
    {
        const std::scoped_lock lock{m_mutex};
        m_lastID.reset();
    }

    /**
     * @brief Take note of an image that came, whatever happens to it afterwards.
     * @param frameID Number that the camera gave it
     */
    void Add(uint64_t frameID)
    {
        const std::scoped_lock lock{m_mutex};
        // After its highest number the camera begins again with a low one.
        if (m_lastID && frameID > *m_lastID)
        {
            m_count += frameID - *m_lastID - 1;
        }
        m_lastID = frameID;
    }

    /**
     * @brief Get how many images got lost.
     * @return Number of images over all starts
     */
    uint64_t GetCount() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_count;
    }

private:
    mutable std::mutex m_mutex;
    std::optional<uint64_t> m_lastID;
    uint64_t m_count{0};
};
} // namespace

/**
 * @brief Use of the SDK for one camera, which ends in the order that the SDK needs. Its functions throw the exceptions of the SDK.
 */
class CCameraConnection::CSession final
{
public:
    /**
     * @param pLogger Logger for the progress of the camera, never null
     */
    explicit CSession(std::shared_ptr<spdlog::logger> pLogger)
        : m_camera("", std::move(pLogger))
    {
        m_camera.SetBufferHandler([this](StApi::IStStreamBuffer& buffer) {
            m_lostFrames.Add(buffer.GetIStStreamBufferInfo()->GetFrameID());
            m_inbox.Accept(buffer);
        });
    }

    /**
     * @brief Connect to a camera and read which images it sends.
     * @param connect Connects the camera
     * @return Nothing, or the failure, after which the session is of no use
     * @throws GenICam::GenericException when `connect` throws one or the camera cannot be read
     */
    std::expected<void, CameraFailure> Connect(const Connector& connect)
    {
        if (const std::expected<void, CameraFailure> connected = connect(m_camera); !connected)
        {
            return connected;
        }
        ShortenWaitForAnswers(m_camera.GetDevice());
        m_format = ReadFormat(RefreshNodeMap());
        return {};
    }

    /**
     * @brief Get which images the camera sends.
     * @return Format that `Connect` read
     */
    const ImageFormat& GetFormat() const noexcept
    {
        return m_format;
    }

    /**
     * @brief Read a number of the camera and its range.
     * @param id Number to read
     * @return The number and its range
     * @throws GenICam::GenericException when they cannot be read
     */
    CameraValueState ReadValue(CameraValueId id)
    {
        const ValueSetting setting = GetValueSetting(id);
        GenApi::INodeMap& nodeMap = SelectColor(setting);
        return UseSetting(setting.pszNode, [&nodeMap, &setting] {
            const GenApi::CFloatPtr pValue(nodeMap.GetNode(setting.pszNode));
            return CameraValueState{.value = pValue->GetValue() / setting.stepsPerUnit, .minimum = pValue->GetMin() / setting.stepsPerUnit, .maximum = pValue->GetMax() / setting.stepsPerUnit};
        });
    }

    /**
     * @brief Change a number of the camera.
     * @param id Number to change
     * @param value New number in the unit of `id`
     * @throws GenICam::GenericException when the camera does not accept it
     */
    void WriteValue(CameraValueId id, double value)
    {
        const ValueSetting setting = GetValueSetting(id);
        GenApi::INodeMap& nodeMap = SelectColor(setting);
        UseSetting(setting.pszNode, [&nodeMap, &setting, value] { GenApi::CFloatPtr(nodeMap.GetNode(setting.pszNode))->SetValue(value * setting.stepsPerUnit); });
    }

    /**
     * @brief Start or stop fitting the white balance to the scene.
     * @param pszAuto What the camera does from now on
     * @throws GenICam::GenericException when the camera cannot do it
     */
    void SetWhiteBalance(const char* pszAuto)
    {
        CNodeMapUtil::SetEnumeration(&RefreshNodeMap(), BALANCE_WHITE_AUTO, pszAuto);
    }

    /**
     * @brief Tell whether the camera is fitting its white balance.
     * @throws GenICam::GenericException when the camera cannot tell
     */
    bool IsWhiteBalanceRunning()
    {
        return ReadText(RefreshNodeMap(), BALANCE_WHITE_AUTO) == BALANCE_WHITE_AUTO_ONCE;
    }

    /**
     * @brief Read what makes the camera capture.
     * @return The trigger in the words of the camera
     * @throws GenICam::GenericException when it cannot be read
     */
    TriggerState ReadTrigger()
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_SELECTOR, TRIGGER_SELECTOR_FRAME_START);
        return TriggerState{.sMode = ReadText(nodeMap, TRIGGER_MODE), .sSource = ReadText(nodeMap, TRIGGER_SOURCE), .groupKey = ReadInteger(nodeMap, ACTION_GROUP_KEY), .groupMask = ReadInteger(nodeMap, ACTION_GROUP_MASK)};
    }

    /**
     * @brief Change what makes the camera capture, as much of it as the camera accepts.
     * @param trigger The trigger in the words of the camera
     * @param bSignalKeys Whether to change the keys of a signal too
     * @throws GenICam::GenericException when the camera rejects something, after the rest was changed, or at once when it does not answer
     */
    void WriteTrigger(const TriggerState& trigger, bool bSignalKeys)
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_SELECTOR, TRIGGER_SELECTOR_FRAME_START);

        std::exception_ptr pFirstRejection;
        // The camera lets the source change only while the mode is on.
        TryToWrite(pFirstRejection, [&nodeMap] { CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_MODE, TRIGGER_MODE_ON); });
        if (bSignalKeys)
        {
            // Before the source, because real cameras took everything back in this order. `Continuous` had left the source at `Action0`, or at `Software` after images on request.
            TryToWrite(pFirstRejection, [&nodeMap, &trigger] { WriteInteger(nodeMap, ACTION_GROUP_MASK, trigger.groupMask); });
            TryToWrite(pFirstRejection, [&nodeMap, &trigger] { WriteInteger(nodeMap, ACTION_GROUP_KEY, trigger.groupKey); });
            // The camera does not tell this one, so nobody knows what it was before.
            TryToWrite(pFirstRejection, [&nodeMap] { WriteInteger(nodeMap, ACTION_DEVICE_KEY, 0); });
        }
        TryToWrite(pFirstRejection, [&nodeMap, &trigger] { CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_SOURCE, trigger.sSource.c_str()); });
        TryToWrite(pFirstRejection, [&nodeMap, &trigger] { CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_MODE, trigger.sMode.c_str()); });

        if (pFirstRejection)
        {
            std::rethrow_exception(pFirstRejection);
        }
    }

    /**
     * @brief Tell whether the camera matches its clock to those of other cameras.
     * @throws GenICam::GenericException when the camera cannot tell
     */
    bool IsClockSyncOn()
    {
        return ReadSwitch(RefreshNodeMap(), PTP_ENABLE);
    }

    /**
     * @brief Start or stop matching the clock of the camera to those of other cameras.
     * @param bOn Whether the camera does it from now on
     * @throws GenICam::GenericException when the camera does not accept it
     */
    void SetClockSync(bool bOn)
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        UseSetting(PTP_ENABLE, [&nodeMap, bOn] { GenApi::CBooleanPtr(nodeMap.GetNode(PTP_ENABLE))->SetValue(bOn); });
    }

    /**
     * @brief Read which clock the camera follows.
     * @return Name of the clock in the words of the camera, or nothing when it follows none
     * @throws GenICam::GenericException when it cannot be read
     */
    std::optional<std::string> ReadClock()
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        // The other settings of the clock were not available in real cameras in which this one was off.
        if (!ReadSwitch(nodeMap, PTP_ENABLE))
        {
            return std::nullopt;
        }

        // The camera tells about its clock only what was true when it got this command.
        UseSetting(PTP_DATA_SET_LATCH, [&nodeMap] { GenApi::CCommandPtr(nodeMap.GetNode(PTP_DATA_SET_LATCH))->Execute(); });
        if (const std::string sStatus = ReadText(nodeMap, PTP_STATUS); sStatus != PTP_STATUS_MASTER && sStatus != PTP_STATUS_SLAVE)
        {
            return std::nullopt;
        }
        return ReadText(nodeMap, PTP_GRANDMASTER_CLOCK_ID);
    }

    /**
     * @brief Count the images that did not reach this computer.
     * @return Number of images since the connection
     */
    uint64_t GetLostFrameCount() const
    {
        return m_lostFrames.GetCount();
    }

    /**
     * @brief Capture in another way from now on, and drop every image that came before.
     * @param mode When the camera captures
     * @param onFrame Gets every image of `Continuous`
     * @throws GenICam::GenericException when the camera cannot capture in this way, after which no images come
     */
    void Start(CaptureMode mode, FrameHandler onFrame)
    {
        m_inbox.Close();
        m_camera.StopAcquisition();
        switch (mode)
        {
        case CaptureMode::Continuous:
            SetUpContinuous();
            m_inbox.Open(std::move(onFrame));
            break;
        case CaptureMode::OnRequest:
            m_camera.SetUpSoftwareTrigger();
            m_inbox.Open({});
            break;
        case CaptureMode::OnSignal:
            SetUpSignal();
            m_inbox.Open({});
            break;
        }

        // Not earlier, because images of the capture before may come until here.
        m_lostFrames.Restart();
        if (const std::expected<void, std::string> started = m_camera.StartAcquisition(); !started)
        {
            // Images may still come when this computer could not stop receiving either.
            m_inbox.Close();
            throw RUNTIME_EXCEPTION(started.error());
        }
    }

    /**
     * @brief Ask the camera for one image and drop every image that came before.
     * @throws GenICam::GenericException when the camera cannot be asked
     */
    void Trigger()
    {
        // The image may come before the command has ended.
        m_inbox.DropWaiting();
        m_camera.ExecuteTrigger();
    }

    /**
     * @brief Wait for the next image and take it out.
     * @param timeout Longest time to wait
     * @return The image, or why it cannot be converted, or nothing when none came
     */
    std::optional<ReceivedFrame> WaitForImage(std::chrono::milliseconds timeout)
    {
        return m_inbox.WaitForFrame(timeout);
    }

private:
    /**
     * @brief Get the settings of the camera, and forget the values that were read before, because the camera changes some on its own.
     * @return Settings that ask the camera again
     */
    GenApi::INodeMap& RefreshNodeMap()
    {
        GenApi::INodeMap& nodeMap = *m_camera.GetDevice().GetRemoteIStPort()->GetINodeMap();
        nodeMap.InvalidateNodes();
        return nodeMap;
    }

    GenApi::INodeMap& SelectColor(const ValueSetting& setting)
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        if (setting.pszColor != nullptr)
        {
            CNodeMapUtil::SetEnumeration(&nodeMap, BALANCE_RATIO_SELECTOR, setting.pszColor);
        }
        return nodeMap;
    }

    void SetUpContinuous()
    {
        GenApi::INodeMap& nodeMap = RefreshNodeMap();
        CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_SELECTOR, TRIGGER_SELECTOR_FRAME_START);
        CNodeMapUtil::SetEnumeration(&nodeMap, TRIGGER_MODE, TRIGGER_MODE_OFF);
    }

    void SetUpSignal()
    {
        GenApi::CNodeMapPtr pNodeMap(&RefreshNodeMap());
        CNodeMapUtil::SetTriggerMode(pNodeMap, TRIGGER_SELECTOR_FRAME_START, TRIGGER_MODE_ON, TRIGGER_SOURCE_ACTION);
        for (const SignalKey& key : SIGNAL_KEYS)
        {
            WriteInteger(*pNodeMap, key.pszNode, key.value);
        }
    }

    // Destroyed from the last to the first: the camera before the inbox and the counter that get its images.
    CFrameInbox m_inbox;
    CLostFrameCounter m_lostFrames;
    ImageFormat m_format;
    CGigECamera m_camera;
};

CCameraConnection::CCameraConnection(std::unique_ptr<CSession> pSession) noexcept
    : m_pSession(std::move(pSession))
{
}

CCameraConnection::~CCameraConnection() = default;

std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> CCameraConnection::Make(const Connector& connect, std::shared_ptr<spdlog::logger> pLogger)
{
    std::unique_ptr<CSession> pSession = std::make_unique<CSession>(std::move(pLogger));
    try
    {
        if (const std::expected<void, CameraFailure> connected = pSession->Connect(connect); !connected)
        {
            return std::unexpected(connected.error());
        }
    }
    catch (const GenICam::GenericException& e)
    {
        return std::unexpected(MakeFailure(e));
    }
    return std::unique_ptr<CCameraConnection>{new CCameraConnection{std::move(pSession)}};
}

const ImageFormat& CCameraConnection::GetFormat() const noexcept
{
    return m_pSession->GetFormat();
}

std::expected<CameraValueState, CameraFailure> CCameraConnection::ReadValue(CameraValueId id)
{
    return Attempt([this, id] { return m_pSession->ReadValue(id); });
}

std::expected<void, CameraFailure> CCameraConnection::WriteValue(CameraValueId id, double value)
{
    return Attempt([this, id, value] { m_pSession->WriteValue(id, value); });
}

std::expected<void, CameraFailure> CCameraConnection::StartWhiteBalance()
{
    return Attempt([this] { m_pSession->SetWhiteBalance(BALANCE_WHITE_AUTO_ONCE); });
}

std::expected<bool, CameraFailure> CCameraConnection::IsWhiteBalanceRunning()
{
    return Attempt([this] { return m_pSession->IsWhiteBalanceRunning(); });
}

std::expected<void, CameraFailure> CCameraConnection::StopWhiteBalance()
{
    return Attempt([this] { m_pSession->SetWhiteBalance(BALANCE_WHITE_AUTO_OFF); });
}

std::expected<TriggerState, CameraFailure> CCameraConnection::ReadTrigger()
{
    return Attempt([this] { return m_pSession->ReadTrigger(); });
}

std::expected<void, CameraFailure> CCameraConnection::WriteTrigger(const TriggerState& trigger, bool bSignalKeys)
{
    return Attempt([this, &trigger, bSignalKeys] { m_pSession->WriteTrigger(trigger, bSignalKeys); });
}

std::expected<bool, CameraFailure> CCameraConnection::ReadClockSync()
{
    return Attempt([this] { return m_pSession->IsClockSyncOn(); });
}

std::expected<void, CameraFailure> CCameraConnection::WriteClockSync(bool bOn)
{
    return Attempt([this, bOn] { m_pSession->SetClockSync(bOn); });
}

std::expected<std::optional<std::string>, CameraFailure> CCameraConnection::ReadClock()
{
    return Attempt([this] { return m_pSession->ReadClock(); });
}

std::expected<void, CameraFailure> CCameraConnection::Start(CaptureMode mode, FrameHandler onFrame)
{
    return Attempt([this, mode, &onFrame] { m_pSession->Start(mode, std::move(onFrame)); });
}

std::expected<void, CameraFailure> CCameraConnection::Trigger()
{
    return Attempt([this] { m_pSession->Trigger(); });
}

std::expected<GrabbedFrame, CameraFailure> CCameraConnection::WaitForImage(std::chrono::milliseconds timeout)
{
    std::optional<ReceivedFrame> frame = m_pSession->WaitForImage(timeout);
    if (!frame)
    {
        return std::unexpected(CameraFailure{.kind = CameraFailureKind::TimedOut, .sCause = std::format("No image came within {}.", timeout)});
    }
    return *std::move(frame);
}

std::expected<uint64_t, CameraFailure> CCameraConnection::ReadLostFrameCount()
{
    return m_pSession->GetLostFrameCount();
}
