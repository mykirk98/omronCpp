#include "CameraConnection.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <future>
#include <latch>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ostream>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraFailure.h"
#include "CameraHub.h"
#include "CameraValue.h"
#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "GrabbedFrame.h"
#include "SignalKeys.h"
#include "config.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Not;
using testing::Optional;
using testing::SizeIs;
using testing::StartsWith;

static constexpr std::chrono::seconds LONG_TIMEOUT{30};
// Shorter than the pauses while connecting, which end with the time. A camera that is there by then is still connected.
static constexpr std::chrono::milliseconds SHORT_TIMEOUT{50};

/**
 * @brief Read the values of an image.
 * @param image Image of 8 bits
 * @return Value of each channel of each pixel, row by row
 */
static std::vector<uint8_t> GetValues(const cv::Mat& image)
{
    return image.reshape(1, 1);
}

using OpenedConnection = std::expected<std::unique_ptr<CCameraConnection>, CameraFailure>;

/**
 * @brief Fixture with a camera of `CAMERA_MAP` that is listed behind another one of its network, and a third camera on another network.
 */
class CCameraConnectionTest : public testing::Test
{
protected:
    CCameraConnectionTest()
    {
        m_firstCamera.AddNeighbor(m_camera);
    }

    /**
     * @brief Connect to a camera.
     * @param sSerialNumber Serial number of the camera
     * @param timeout Time for the connection
     * @return What the connecting returned
     */
    OpenedConnection Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout = SHORT_TIMEOUT)
    {
        return m_hub.Open(sSerialNumber, timeout, m_stopSource.get_token());
    }

    /**
     * @brief Expect that the camera of the table does not get connected, and that only the caller learns why.
     * @param kind What the caller learns
     * @param sCause Part of the cause that the caller learns
     * @param timeout Time for the connection
     */
    void ExpectFailure(CameraFailureKind kind, const std::string& sCause, std::chrono::milliseconds timeout = SHORT_TIMEOUT)
    {
        const OpenedConnection connection = Open(m_known.sSerialNumber, timeout);

        ASSERT_FALSE(connection);
        EXPECT_EQ(connection.error().kind, kind);
        EXPECT_THAT(connection.error().sCause, HasSubstr(sCause));
        EXPECT_FALSE(m_camera.IsConnected());
        EXPECT_FALSE(m_camera.IsReceiving());
        EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeCamera m_firstCamera{"first", m_known.sHostAddress};
    CFakeCamera m_distantCamera{"distant", m_known.sHostAddress};
    CFakeSystem m_system{m_distantCamera, m_firstCamera};
    CCameraHub m_hub{m_log.GetLogger()};
    std::stop_source m_stopSource;
};

/**
 * @brief Fixture whose parameter is the position of one of the three cameras.
 */
class CCameraConnectionChoiceTest : public CCameraConnectionTest, public testing::WithParamInterface<size_t>
{
};

TEST_P(CCameraConnectionChoiceTest, shouldConnectOnlyToNamedCamera)
{
    const std::array<std::string, 3> serialNumbers{m_known.sSerialNumber, "first", "distant"};
    const std::array<std::reference_wrapper<const CFakeCamera>, 3> cameras{m_camera, m_firstCamera, m_distantCamera};
    const std::array<std::map<std::string, std::string>, 3> settingsBefore{m_camera.GetCameraSettings(), m_firstCamera.GetCameraSettings(), m_distantCamera.GetCameraSettings()};

    const OpenedConnection connection = Open(serialNumbers.at(GetParam()));

    ASSERT_TRUE(connection);
    for (size_t i = 0; i < cameras.size(); ++i)
    {
        const CFakeCamera& camera = cameras.at(i);
        const bool bNamed = i == GetParam();
        EXPECT_EQ(camera.IsConnected(), bNamed);
        EXPECT_EQ(camera.GetConnectionCount(), bNamed ? 1 : 0);
        if (!bNamed)
        {
            EXPECT_EQ(camera.GetCameraSettings(), settingsBefore.at(i));
        }
    }
}

INSTANTIATE_TEST_SUITE_P(EachCamera, CCameraConnectionChoiceTest, testing::Range(size_t{0}, size_t{3}));

TEST_F(CCameraConnectionTest, shouldChangeNothingButAddressWhenConnecting)
{
    std::map<std::string, std::string> settingsBefore = m_camera.GetCameraSettings();

    const OpenedConnection connection = Open(m_known.sSerialNumber);

    ASSERT_TRUE(connection);
    std::map<std::string, std::string> settings = m_camera.GetCameraSettings();
    settings.erase(CAMERA_IP_ADDRESS);
    settingsBefore.erase(CAMERA_IP_ADDRESS);
    EXPECT_EQ(settings, settingsBefore);
    EXPECT_FALSE(m_camera.IsReceiving());
    EXPECT_EQ(m_camera.GetStartCount(), 0);
}

TEST_F(CCameraConnectionTest, shouldGiveCameraItsAddressFromTable)
{
    const OpenedConnection connection = Open(m_known.sSerialNumber);

    ASSERT_TRUE(connection);
    EXPECT_EQ(m_camera.GetSetting(CAMERA_IP_ADDRESS), m_known.sAddress);
}

TEST_F(CCameraConnectionTest, shouldKeepAddressOfCameraThatIsNotInTable)
{
    const std::string sAddressBefore = m_firstCamera.GetSetting(CAMERA_IP_ADDRESS);

    const OpenedConnection connection = Open("first");

    ASSERT_TRUE(connection);
    EXPECT_EQ(m_firstCamera.GetSetting(CAMERA_IP_ADDRESS), sAddressBefore);
}

TEST(CameraConnectionAddressTest, shouldKeepAddressWhenTableNamesAnotherNetwork)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, "10.0.0.1"};
    CFakeSystem system{camera};
    CCameraHub hub{log.GetLogger()};
    const std::string sAddressBefore = camera.GetSetting(CAMERA_IP_ADDRESS);

    const OpenedConnection connection = hub.Open(known.sSerialNumber, SHORT_TIMEOUT, {});

    ASSERT_TRUE(connection);
    EXPECT_EQ(camera.GetSetting(CAMERA_IP_ADDRESS), sAddressBefore);
}

TEST_F(CCameraConnectionTest, shouldConnectWhenCameraAppearsLater)
{
    int iSearches = 0;
    m_camera.SetPluggedIn(false);
    m_firstCamera.SetOnSearch([this, &iSearches] { m_camera.SetPluggedIn(++iSearches >= 2); });

    const OpenedConnection connection = Open(m_known.sSerialNumber, LONG_TIMEOUT);

    ASSERT_TRUE(connection);
    EXPECT_TRUE(m_camera.IsConnected());
    EXPECT_EQ(m_firstCamera.GetConnectionCount(), 0);
}

TEST(CameraConnectionInterfaceTest, shouldConnectWhenNetworkInterfaceAppearsLater)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress};
    CFakeCamera otherCamera{"other", known.sHostAddress};
    CFakeSystem system{otherCamera};
    CCameraHub hub{log.GetLogger()};
    int iSearches = 0;
    otherCamera.SetOnSearch([&system, &camera, &iSearches] {
        if (++iSearches == 1)
        {
            system.AddInterface(camera);
        }
    });

    const OpenedConnection connection = hub.Open(known.sSerialNumber, LONG_TIMEOUT, {});

    ASSERT_TRUE(connection);
    EXPECT_TRUE(camera.IsConnected());
}

TEST_F(CCameraConnectionTest, shouldGiveUpWhenCameraDoesNotAppear)
{
    int iSearches = 0;
    m_camera.SetPluggedIn(false);
    m_firstCamera.SetOnSearch([&iSearches] { ++iSearches; });

    ExpectFailure(CameraFailureKind::TimedOut, m_known.sSerialNumber);

    EXPECT_EQ(iSearches, 1);
}

TEST_F(CCameraConnectionTest, shouldUseOneTimeoutForFindingAndConnecting)
{
    // The camera disappears again when it gets its address. An attempt to connect follows after a second or when the time is over, so less than a second allows only one.
    constexpr std::chrono::milliseconds TIMEOUT{1500};
    constexpr std::chrono::milliseconds TIME_UNTIL_FOUND{600};
    int iAttempts = 0;
    m_camera.SetPluggedIn(false);
    const std::chrono::steady_clock::time_point foundAt = std::chrono::steady_clock::now() + TIME_UNTIL_FOUND;
    m_firstCamera.SetOnSearch([this, &iAttempts, foundAt] {
        const bool bConnecting = m_firstCamera.IsExecuted(GEV_DEVICE_FORCE_IP);
        iAttempts += bConnecting ? 1 : 0;
        m_camera.SetPluggedIn(!bConnecting && std::chrono::steady_clock::now() >= foundAt);
    });

    ExpectFailure(CameraFailureKind::TimedOut, m_known.sAddress, TIMEOUT);

    EXPECT_EQ(iAttempts, 1);
}

TEST_F(CCameraConnectionTest, shouldNotUseSdkWhenAlreadyStopped)
{
    int iOpenings = 0;
    m_system.SetOnOpen([&iOpenings] { ++iOpenings; });
    m_stopSource.request_stop();

    ExpectFailure(CameraFailureKind::Stopped, "", LONG_TIMEOUT);

    EXPECT_EQ(iOpenings, 0);
}

TEST_F(CCameraConnectionTest, shouldNotTouchCameraWhenStoppedWhileSdkStarts)
{
    const std::map<std::string, std::string> settingsBefore = m_camera.GetCameraSettings();
    int iSearches = 0;
    m_firstCamera.SetOnSearch([&iSearches] { ++iSearches; });
    m_system.SetOnOpen([this] { m_stopSource.request_stop(); });

    ExpectFailure(CameraFailureKind::Stopped, "", LONG_TIMEOUT);

    EXPECT_EQ(m_camera.GetCameraSettings(), settingsBefore);
    EXPECT_FALSE(m_firstCamera.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_EQ(iSearches, 0);
}

TEST_F(CCameraConnectionTest, shouldEndWithSearchUnderWayWhenStopped)
{
    int iSearches = 0;
    m_camera.SetPluggedIn(false);
    m_firstCamera.SetOnSearch([this, &iSearches] {
        ++iSearches;
        m_stopSource.request_stop();
    });

    ExpectFailure(CameraFailureKind::Stopped, "", LONG_TIMEOUT);

    EXPECT_EQ(iSearches, 1);
}

TEST_F(CCameraConnectionTest, shouldEndWithAttemptUnderWayWhenStopped)
{
    int iAttempts = 0;
    m_firstCamera.SetOnSearch([this, &iAttempts] {
        ++iAttempts;
        m_stopSource.request_stop();
    });

    ExpectFailure(CameraFailureKind::Stopped, "", LONG_TIMEOUT);

    EXPECT_EQ(iAttempts, 1);
}

TEST_F(CCameraConnectionTest, shouldDisconnectWhenStoppedRightAfterConnecting)
{
    m_camera.SetOnWrite("LinkCommandTimeout", [this] { m_stopSource.request_stop(); });

    ExpectFailure(CameraFailureKind::Stopped, "");

    EXPECT_EQ(m_camera.GetConnectionCount(), 1);
}

TEST_F(CCameraConnectionTest, shouldReportStopWhenSearchUnderWayFails)
{
    m_camera.SetPluggedIn(false);
    m_firstCamera.SetOnSearch([this] {
        m_stopSource.request_stop();
        throw RUNTIME_EXCEPTION("the network is down");
    });

    ExpectFailure(CameraFailureKind::Stopped, "", LONG_TIMEOUT);
}

TEST_F(CCameraConnectionTest, shouldReportThatSdkCannotStart)
{
    m_system.SetOnOpen([] { throw RUNTIME_EXCEPTION("the network is down"); });

    ExpectFailure(CameraFailureKind::Failed, "the network is down");
}

TEST_F(CCameraConnectionTest, shouldReportUnreadableCamera)
{
    m_camera.SetOnRead([] { throw RUNTIME_EXCEPTION("the network is down"); });

    ExpectFailure(CameraFailureKind::Failed, "the network is down");
}

TEST(CameraConnectionFormatTest, shouldNotConnectWhenFormatCannotBeRead)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress, "PayloadSize"};
    CFakeSystem system{camera};
    CCameraHub hub{log.GetLogger()};

    const OpenedConnection connection = hub.Open(known.sSerialNumber, SHORT_TIMEOUT, {});

    ASSERT_FALSE(connection);
    EXPECT_EQ(connection.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(connection.error().sCause, HasSubstr("PayloadSize"));
    EXPECT_FALSE(camera.IsConnected());
}

/**
 * @brief Name that a camera gives a format, and the kind of pixels that it stands for.
 */
struct NamedFormat
{
    std::string sName;     ///< Name in the words of the camera
    PixelClass pixelClass; ///< Kind of the pixels
};

static void PrintTo(const NamedFormat& format, std::ostream* pStream)
{
    *pStream << format.sName;
}

class CCameraConnectionFormatTest : public CCameraConnectionTest, public testing::WithParamInterface<NamedFormat>
{
};

TEST_P(CCameraConnectionFormatTest, shouldTellWhichImagesCameraSends)
{
    m_camera.ChangeSetting("PixelFormat", GetParam().sName);

    const OpenedConnection connection = Open(m_known.sSerialNumber);

    ASSERT_TRUE(connection);
    const ImageFormat& format = (*connection)->GetFormat();
    EXPECT_EQ(format.iWidth, IMAGE_WIDTH);
    EXPECT_EQ(format.iHeight, IMAGE_HEIGHT);
    EXPECT_EQ(format.bytesPerFrame, IMAGE_WIDTH * IMAGE_HEIGHT);
    EXPECT_EQ(format.sPixelFormat, GetParam().sName);
    EXPECT_EQ(format.pixelClass, GetParam().pixelClass);
}

INSTANTIATE_TEST_SUITE_P(EachFormat, CCameraConnectionFormatTest,
                         testing::Values(NamedFormat{"Mono8", PixelClass::Mono8},
                                         NamedFormat{"BayerRG8", PixelClass::Bayer8},
                                         NamedFormat{"BayerGR8", PixelClass::Bayer8},
                                         NamedFormat{"BayerGB8", PixelClass::Bayer8},
                                         NamedFormat{"BayerBG8", PixelClass::Bayer8},
                                         NamedFormat{"Mono12", PixelClass::Other},
                                         NamedFormat{"BayerRG12", PixelClass::Other},
                                         NamedFormat{"RGB8", PixelClass::Other}));

/**
 * @brief Fixture with a connection to the camera of the table.
 */
class CConnectedCameraTest : public CCameraConnectionTest
{
protected:
    void SetUp() override
    {
        OpenedConnection connection = Open(m_known.sSerialNumber);
        ASSERT_TRUE(connection);
        m_pConnection = std::move(*connection);
    }

    /**
     * @brief Expect that a certain number of images got lost since the connection.
     * @param count Number of images
     */
    void ExpectLost(uint64_t count) const
    {
        const std::expected<uint64_t, CameraFailure> lostCount = m_pConnection->ReadLostFrameCount();
        ASSERT_TRUE(lostCount);
        EXPECT_EQ(*lostCount, count);
    }

    std::unique_ptr<CCameraConnection> m_pConnection;
};

/**
 * @brief Expect that the camera did not do what it was asked to do.
 * @param result What the connection returned
 * @param kind Kind of the failure
 * @param sCause Part of the cause
 */
template <typename Value>
static void ExpectFailed(const std::expected<Value, CameraFailure>& result, CameraFailureKind kind, const std::string& sCause)
{
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().kind, kind);
    EXPECT_THAT(result.error().sCause, HasSubstr(sCause));
}

/**
 * @brief Number of the camera that has just been switched on, and one that it is told to use, both in the words of the camera and in ours.
 */
struct ValueCase
{
    CameraValueId id;        ///< Which number
    CameraValueState state;  ///< The number and its range in the unit of `CameraValueId`
    double newValue;         ///< Another number in that unit
    std::string sNode;       ///< Name that the camera gives the setting
    std::string sNewSetting; ///< What the camera says when it uses the other number
};

static void PrintTo(const ValueCase& valueCase, std::ostream* pStream)
{
    *pStream << valueCase.sNode << " " << static_cast<int>(valueCase.id);
}

class CCameraValueTest : public CConnectedCameraTest, public testing::WithParamInterface<ValueCase>
{
protected:
    /**
     * @brief Expect that the camera uses a number now.
     * @param value The number
     */
    void ExpectValue(double value) const
    {
        const std::expected<CameraValueState, CameraFailure> state = m_pConnection->ReadValue(GetParam().id);
        ASSERT_TRUE(state);
        EXPECT_DOUBLE_EQ(state->value, value);
    }
};

TEST_P(CCameraValueTest, shouldReadNumberAndItsRange)
{
    const std::expected<CameraValueState, CameraFailure> state = m_pConnection->ReadValue(GetParam().id);

    ASSERT_TRUE(state);
    EXPECT_DOUBLE_EQ(state->value, GetParam().state.value);
    EXPECT_DOUBLE_EQ(state->minimum, GetParam().state.minimum);
    EXPECT_DOUBLE_EQ(state->maximum, GetParam().state.maximum);
}

TEST_P(CCameraValueTest, shouldWriteNumber)
{
    ASSERT_TRUE(m_pConnection->WriteValue(GetParam().id, GetParam().newValue));

    EXPECT_EQ(m_camera.GetSetting(GetParam().sNode), GetParam().sNewSetting);
    ExpectValue(GetParam().newValue);
}

TEST_P(CCameraValueTest, shouldWriteBothEndsOfRange)
{
    for (const double value : {GetParam().state.minimum, GetParam().state.maximum})
    {
        const std::expected<void, CameraFailure> written = m_pConnection->WriteValue(GetParam().id, value);

        EXPECT_TRUE(written) << written.error().sCause;
        ExpectValue(value);
    }
}

TEST_P(CCameraValueTest, shouldReportNumberThatCameraRejects)
{
    ExpectFailed(m_pConnection->WriteValue(GetParam().id, GetParam().state.maximum * 1.01), CameraFailureKind::Failed, GetParam().sNode);
    ExpectFailed(m_pConnection->WriteValue(GetParam().id, -1), CameraFailureKind::Failed, GetParam().sNode);

    ExpectValue(GetParam().state.value);
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

INSTANTIATE_TEST_SUITE_P(EachValue, CCameraValueTest,
                         testing::Values(ValueCase{CameraValueId::ExposureMs, {45.345, 0.001, 16777.215}, 12.5, "ExposureTime", "12500"},
                                         ValueCase{CameraValueId::GainDb, {5.7, 0, 20.8}, 12.3, "Gain", "123"},
                                         ValueCase{CameraValueId::FrameRate, {21.954, 0.0596047, 21.954}, 3, "AcquisitionFrameRate", "3"},
                                         ValueCase{CameraValueId::BalanceRed, {24, 0, 959}, 40, "BalanceRatio", "40"},
                                         ValueCase{CameraValueId::BalanceBlue, {99, 0, 959}, 80, "BalanceRatio", "80"}));

TEST_F(CConnectedCameraTest, shouldChangeNothingWhenNumberIsWrittenBack)
{
    for (const std::string& sExposure : {"1001", "2007", "45345"})
    {
        m_camera.ChangeSetting("ExposureTime", sExposure);
        const std::expected<CameraValueState, CameraFailure> state = m_pConnection->ReadValue(CameraValueId::ExposureMs);
        ASSERT_TRUE(state);

        ASSERT_TRUE(m_pConnection->WriteValue(CameraValueId::ExposureMs, state->value));

        EXPECT_EQ(m_camera.GetSetting("ExposureTime"), sExposure);
    }
}

TEST_F(CConnectedCameraTest, shouldChangeOnlyNamedColor)
{
    ASSERT_TRUE(m_pConnection->WriteValue(CameraValueId::BalanceRed, 40));

    const std::expected<CameraValueState, CameraFailure> blue = m_pConnection->ReadValue(CameraValueId::BalanceBlue);
    ASSERT_TRUE(blue);
    EXPECT_DOUBLE_EQ(blue->value, 99);
}

TEST_F(CConnectedCameraTest, shouldReadNumberThatCameraChangedOnItsOwn)
{
    ASSERT_TRUE(m_pConnection->ReadValue(CameraValueId::FrameRate));
    m_camera.ChangeSetting("HighestFrameRate", "9");
    m_camera.ChangeSetting("AcquisitionFrameRate", "8.5");

    const std::expected<CameraValueState, CameraFailure> state = m_pConnection->ReadValue(CameraValueId::FrameRate);

    ASSERT_TRUE(state);
    EXPECT_DOUBLE_EQ(state->value, 8.5);
    EXPECT_DOUBLE_EQ(state->maximum, 9);
}

TEST_F(CConnectedCameraTest, shouldWriteNumberThatCameraHasBegunToAccept)
{
    ASSERT_TRUE(m_pConnection->ReadValue(CameraValueId::FrameRate));
    m_camera.ChangeSetting("HighestFrameRate", "70");

    EXPECT_TRUE(m_pConnection->WriteValue(CameraValueId::FrameRate, 60));
}

TEST_F(CConnectedCameraTest, shouldBalanceWhiteOnce)
{
    EXPECT_EQ(m_pConnection->IsWhiteBalanceRunning(), false);

    ASSERT_TRUE(m_pConnection->StartWhiteBalance());
    EXPECT_EQ(m_camera.GetSetting("BalanceWhiteAuto"), "Once");
    EXPECT_EQ(m_pConnection->IsWhiteBalanceRunning(), true);

    m_camera.ChangeSetting("BalanceWhiteAuto", "Off");
    EXPECT_EQ(m_pConnection->IsWhiteBalanceRunning(), false);
}

TEST_F(CConnectedCameraTest, shouldStopWhiteBalanceEarly)
{
    ASSERT_TRUE(m_pConnection->StartWhiteBalance());

    ASSERT_TRUE(m_pConnection->StopWhiteBalance());

    EXPECT_EQ(m_camera.GetSetting("BalanceWhiteAuto"), "Off");
    EXPECT_EQ(m_pConnection->IsWhiteBalanceRunning(), false);
}

TEST(MonochromeCameraTest, shouldReportThatThereIsNoWhiteBalance)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress, "BalanceWhiteAuto"};
    CFakeSystem system{camera};
    CCameraHub hub{log.GetLogger()};
    const OpenedConnection connection = hub.Open(known.sSerialNumber, SHORT_TIMEOUT, {});
    ASSERT_TRUE(connection);

    ExpectFailed((*connection)->StartWhiteBalance(), CameraFailureKind::Failed, "BalanceWhiteAuto");
    ExpectFailed((*connection)->IsWhiteBalanceRunning(), CameraFailureKind::Failed, "BalanceWhiteAuto");
    ExpectFailed((*connection)->StopWhiteBalance(), CameraFailureKind::Failed, "BalanceWhiteAuto");
}

static void PrintTo(const TriggerState& trigger, std::ostream* pStream)
{
    *pStream << trigger.sMode << " " << trigger.sSource << " " << trigger.groupKey << " " << trigger.groupMask;
}

// Keys of a signal that another program left in a camera. None of them is one that our signal has.
static constexpr int64_t FIRST_DEVICE_KEY = 70;
static constexpr int64_t FIRST_GROUP_KEY = 80;
static constexpr int64_t FIRST_GROUP_MASK = 90;

/**
 * @brief Fixture whose parameter is what makes the camera capture before the program uses it.
 */
class CCameraTriggerTest : public CConnectedCameraTest, public testing::WithParamInterface<TriggerState>
{
protected:
    void SetUp() override
    {
        // Like a real camera, this one lets the source change only while the mode is `On`.
        m_camera.ChangeSetting(TRIGGER_SELECTOR, TRIGGER_SELECTOR_FRAME_START);
        m_camera.ChangeSetting(TRIGGER_MODE, TRIGGER_MODE_ON);
        m_camera.ChangeSetting(TRIGGER_SOURCE, GetParam().sSource);
        m_camera.ChangeSetting(TRIGGER_MODE, GetParam().sMode);
        // The computer has to find the trigger of the images behind another one.
        m_camera.ChangeSetting(TRIGGER_SELECTOR, TRIGGER_SELECTOR_EXPOSURE_START);
        m_camera.ChangeSetting("ActionDeviceKeyRegister", std::to_string(FIRST_DEVICE_KEY));
        m_camera.ChangeSetting("ActionGroupKeyRegister", std::to_string(FIRST_GROUP_KEY));
        m_camera.ChangeSetting("ActionGroupMaskRegister", std::to_string(FIRST_GROUP_MASK));
        CConnectedCameraTest::SetUp();
    }

    /**
     * @brief Expect that the camera tells the trigger that it had at first.
     */
    void ExpectFirstTrigger() const
    {
        const std::expected<TriggerState, CameraFailure> trigger = m_pConnection->ReadTrigger();
        ASSERT_TRUE(trigger);
        EXPECT_EQ(trigger->sMode, GetParam().sMode);
        EXPECT_EQ(trigger->sSource, GetParam().sSource);
        EXPECT_EQ(trigger->groupKey, FIRST_GROUP_KEY);
        EXPECT_EQ(trigger->groupMask, FIRST_GROUP_MASK);
    }

    /**
     * @brief Expect that the camera has a certain device key, which it does not tell to a computer.
     * @param deviceKey The key
     */
    void ExpectDeviceKey(int64_t deviceKey) const
    {
        EXPECT_EQ(m_camera.GetSetting("ActionDeviceKeyRegister"), std::to_string(deviceKey));
    }
};

TEST_P(CCameraTriggerTest, shouldPutTriggerBackAfterEachMode)
{
    ExpectFirstTrigger();
    const std::expected<TriggerState, CameraFailure> trigger = m_pConnection->ReadTrigger();
    ASSERT_TRUE(trigger);

    for (const CaptureMode mode : {CaptureMode::Continuous, CaptureMode::OnRequest})
    {
        ASSERT_TRUE(m_pConnection->Start(mode, [](const GrabbedFrame&) {}));

        const std::expected<void, CameraFailure> written = m_pConnection->WriteTrigger(*trigger, false);

        EXPECT_TRUE(written) << written.error().sCause;
        ExpectFirstTrigger();
        ExpectDeviceKey(FIRST_DEVICE_KEY);
    }
}

TEST_P(CCameraTriggerTest, shouldPutTriggerAndKeysBackAfterSignals)
{
    const std::expected<TriggerState, CameraFailure> trigger = m_pConnection->ReadTrigger();
    ASSERT_TRUE(trigger);
    for (const CaptureMode mode : {CaptureMode::OnSignal, CaptureMode::Continuous})
    {
        ASSERT_TRUE(m_pConnection->Start(mode, [](const GrabbedFrame&) {}));
    }

    const std::expected<void, CameraFailure> written = m_pConnection->WriteTrigger(*trigger, true);

    EXPECT_TRUE(written) << written.error().sCause;
    ExpectFirstTrigger();
    ExpectDeviceKey(0);
}

TEST_P(CCameraTriggerTest, shouldLeaveKeysAloneUnlessToldToPutThemBack)
{
    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnSignal, {}));
    const std::expected<TriggerState, CameraFailure> trigger = m_pConnection->ReadTrigger();
    ASSERT_TRUE(trigger);

    ASSERT_TRUE(m_pConnection->WriteTrigger({.sMode = GetParam().sMode, .sSource = GetParam().sSource}, false));

    const std::expected<TriggerState, CameraFailure> triggerAfter = m_pConnection->ReadTrigger();
    ASSERT_TRUE(triggerAfter);
    EXPECT_EQ(triggerAfter->sMode, GetParam().sMode);
    EXPECT_EQ(triggerAfter->sSource, GetParam().sSource);
    EXPECT_EQ(triggerAfter->groupKey, trigger->groupKey);
    EXPECT_EQ(triggerAfter->groupMask, trigger->groupMask);
}

INSTANTIATE_TEST_SUITE_P(EachTrigger, CCameraTriggerTest,
                         testing::Values(TriggerState{TRIGGER_MODE_OFF, "Line0"}, TriggerState{TRIGGER_MODE_OFF, "Action0"}, TriggerState{TRIGGER_MODE_ON, "Line0"}, TriggerState{TRIGGER_MODE_ON, TRIGGER_SOURCE_SOFTWARE}),
                         [](const testing::TestParamInfo<TriggerState>& info) { return info.param.sMode + info.param.sSource; });

TEST_F(CConnectedCameraTest, shouldReportTriggerThatCameraRejects)
{
    ExpectFailed(m_pConnection->WriteTrigger({.sMode = TRIGGER_MODE_ON, .sSource = "Nowhere"}, false), CameraFailureKind::Failed, "Cannot set TriggerSource to Nowhere");
}

/**
 * @brief Fixture with a camera that captured on signals and captures on its own again, as before the program used it. What it has to get back is in `m_trigger` and, with the key that it does not tell, in `m_firstSettings`.
 */
class CSignaledCameraTest : public CConnectedCameraTest
{
protected:
    void SetUp() override
    {
        m_camera.ChangeSetting("ActionGroupKeyRegister", std::to_string(FIRST_GROUP_KEY));
        m_camera.ChangeSetting("ActionGroupMaskRegister", std::to_string(FIRST_GROUP_MASK));
        CConnectedCameraTest::SetUp();
        m_firstSettings = GetTriggerSettings();
        const std::expected<TriggerState, CameraFailure> trigger = m_pConnection->ReadTrigger();
        ASSERT_TRUE(trigger);
        m_trigger = *trigger;
        for (const CaptureMode mode : {CaptureMode::OnSignal, CaptureMode::Continuous})
        {
            ASSERT_TRUE(m_pConnection->Start(mode, [](const GrabbedFrame&) {}));
        }
    }

    /**
     * @brief Read the settings of the camera that `WriteTrigger` puts back.
     * @return Values as text, by the name of the node
     */
    std::map<std::string, std::string> GetTriggerSettings() const
    {
        std::map<std::string, std::string> settings;
        for (const std::string sNode : {TRIGGER_MODE, TRIGGER_SOURCE, "ActionDeviceKeyRegister", "ActionGroupKeyRegister", "ActionGroupMaskRegister"})
        {
            settings[sNode] = m_camera.GetSetting(sNode);
        }
        return settings;
    }

    TriggerState m_trigger;
    std::map<std::string, std::string> m_firstSettings;
};

// This is how real cameras were seen to take the keys back. Nobody has tried it in another order.
TEST_F(CSignaledCameraTest, shouldPutKeysBackWhileCameraStillWaitsForSignal)
{
    std::vector<std::string> changes;
    std::map<std::string, std::string> lastSettings = GetTriggerSettings();
    for (const auto& [sNode, sFirstValue] : m_firstSettings)
    {
        m_camera.SetOnWrite(sNode, [this, &changes, &lastSettings] {
            const std::map<std::string, std::string> settings = GetTriggerSettings();
            for (const auto& [sName, sValue] : settings)
            {
                if (lastSettings.at(sName) != sValue)
                {
                    changes.push_back(sName + " " + sValue);
                }
            }
            lastSettings = settings;
        });
    }

    ASSERT_TRUE(m_pConnection->WriteTrigger(m_trigger, true));

    EXPECT_THAT(changes, ElementsAre("TriggerMode On", "ActionGroupMaskRegister 90", "ActionGroupKeyRegister 80", "ActionDeviceKeyRegister 0", "TriggerSource Line0", "TriggerMode Off"));
}

TEST_F(CSignaledCameraTest, shouldPutBackKeysThatCameraTookBeforeStartFailed)
{
    ASSERT_TRUE(m_pConnection->WriteTrigger(m_trigger, true));
    m_camera.LockSetting("ActionGroupMaskRegister");
    ExpectFailed(m_pConnection->Start(CaptureMode::OnSignal, {}), CameraFailureKind::Failed, "ActionGroupMask");
    ASSERT_NE(GetTriggerSettings(), m_firstSettings);

    ExpectFailed(m_pConnection->WriteTrigger(m_trigger, true), CameraFailureKind::Failed, "ActionGroupMask");

    EXPECT_EQ(GetTriggerSettings(), m_firstSettings);
}

TEST_F(CSignaledCameraTest, shouldReportFirstSettingThatCameraRejects)
{
    m_camera.LockSetting("ActionGroupKeyRegister");
    m_camera.LockSetting(TRIGGER_SOURCE);

    ExpectFailed(m_pConnection->WriteTrigger(m_trigger, true), CameraFailureKind::Failed, "ActionGroupKey");
}

TEST_F(CSignaledCameraTest, shouldGiveUpAtOnceWheneverCameraStopsAnswering)
{
    std::chrono::duration<double> waitedBefore{0};
    for (int iAnswers = 0;; ++iAnswers)
    {
        SCOPED_TRACE(iAnswers);
        m_camera.StopAnswering(iAnswers);
        const std::expected<void, CameraFailure> written = m_pConnection->WriteTrigger(m_trigger, true);
        if (written)
        {
            // It answers at least once for the selector, for each of the five settings, and again for the mode.
            EXPECT_GE(iAnswers, 7);
            break;
        }

        ASSERT_EQ(written.error().kind, CameraFailureKind::TimedOut);
        // Only one command waited for an answer.
        EXPECT_LT(m_camera.GetTimeWaited() - waitedBefore, std::chrono::milliseconds{500});
        waitedBefore = m_camera.GetTimeWaited();
    }
}

TEST_F(CSignaledCameraTest, shouldGiveUpOnSilentCameraAlsoAfterItRejectedSetting)
{
    m_camera.LockSetting("ActionGroupMaskRegister");
    bool bUnplugged = false;
    m_camera.SetOnWrite("ActionGroupKeyRegister", [this, &bUnplugged] {
        if (!bUnplugged && m_camera.GetSetting("ActionGroupKeyRegister") == std::to_string(FIRST_GROUP_KEY))
        {
            bUnplugged = true;
            m_camera.StopAnswering();
        }
    });

    ExpectFailed(m_pConnection->WriteTrigger(m_trigger, true), CameraFailureKind::TimedOut, "ActionDeviceKey");

    EXPECT_LT(m_camera.GetTimeWaited(), std::chrono::milliseconds{500});
}

/**
 * @brief Setting that the camera does not let the computer change, and what it keeps of the program then.
 */
struct RejectedSetting
{
    std::string sNode; ///< Name of the setting, or of its register for a key
    std::string sName; ///< Name that the cause of the failure tells
    std::string sKept; ///< Setting that keeps the value of the program
};

static void PrintTo(const RejectedSetting& setting, std::ostream* pStream)
{
    *pStream << setting.sName;
}

class CRejectedSettingTest : public CSignaledCameraTest, public testing::WithParamInterface<RejectedSetting>
{
};

TEST_P(CRejectedSettingTest, shouldStillPutEverythingElseBack)
{
    std::map<std::string, std::string> expectedSettings = m_firstSettings;
    expectedSettings.at(GetParam().sKept) = m_camera.GetSetting(GetParam().sKept);
    ASSERT_NE(expectedSettings, m_firstSettings);
    m_camera.LockSetting(GetParam().sNode);

    ExpectFailed(m_pConnection->WriteTrigger(m_trigger, true), CameraFailureKind::Failed, GetParam().sName);

    EXPECT_EQ(GetTriggerSettings(), expectedSettings);
}

// Without the mode `On`, the camera does not let the source change either.
INSTANTIATE_TEST_SUITE_P(EachSetting, CRejectedSettingTest,
                         testing::Values(RejectedSetting{"ActionGroupMaskRegister", "ActionGroupMask", "ActionGroupMaskRegister"},
                                         RejectedSetting{"ActionGroupKeyRegister", "ActionGroupKey", "ActionGroupKeyRegister"},
                                         RejectedSetting{"ActionDeviceKeyRegister", "ActionDeviceKey", "ActionDeviceKeyRegister"},
                                         RejectedSetting{TRIGGER_SOURCE, TRIGGER_SOURCE, TRIGGER_SOURCE},
                                         RejectedSetting{TRIGGER_MODE, TRIGGER_MODE, TRIGGER_SOURCE}),
                         [](const testing::TestParamInfo<RejectedSetting>& info) { return info.param.sName; });

TEST_F(CConnectedCameraTest, shouldSwitchClockSyncOnAndOff)
{
    EXPECT_EQ(m_pConnection->ReadClockSync(), false);

    ASSERT_TRUE(m_pConnection->WriteClockSync(true));
    EXPECT_EQ(m_camera.GetSetting("PtpEnable"), "1");
    EXPECT_EQ(m_pConnection->ReadClockSync(), true);

    ASSERT_TRUE(m_pConnection->WriteClockSync(false));
    EXPECT_EQ(m_camera.GetSetting("PtpEnable"), "0");
    EXPECT_EQ(m_pConnection->ReadClockSync(), false);
}

TEST_F(CConnectedCameraTest, shouldReportClockSyncThatCameraRejects)
{
    m_camera.LockSetting("PtpEnable");

    ExpectFailed(m_pConnection->WriteClockSync(true), CameraFailureKind::Failed, "PtpEnable");
}

TEST_F(CConnectedCameraTest, shouldNameNoClockWhileClockSyncIsOff)
{
    m_camera.SetClock("Master", 7);

    const std::expected<std::optional<std::string>, CameraFailure> clock = m_pConnection->ReadClock();

    ASSERT_TRUE(clock) << clock.error().sCause;
    EXPECT_EQ(*clock, std::nullopt);
}

/**
 * @brief Fixture with a camera that matches its clock to those of others.
 */
class CClockSyncTest : public CConnectedCameraTest
{
protected:
    // Numbers of real clocks need more bits than a floating-point number has for them.
    static constexpr uint64_t CLOCK = 0x0011'22FF'FE33'4455;
    static constexpr uint64_t OTHER_CLOCK = CLOCK + 1;

    void SetUp() override
    {
        CConnectedCameraTest::SetUp();
        ASSERT_TRUE(m_pConnection->WriteClockSync(true));
    }

    /**
     * @brief Read the clock that the camera follows.
     * @return Name of the clock, or nothing when the camera follows none or does not tell
     */
    std::optional<std::string> ReadClock() const
    {
        const std::expected<std::optional<std::string>, CameraFailure> clock = m_pConnection->ReadClock();
        EXPECT_TRUE(clock) << clock.error().sCause;
        return clock.value_or(std::nullopt);
    }
};

TEST_F(CClockSyncTest, shouldNameSameClockForAllThatFollowIt)
{
    m_camera.SetClock("Master", CLOCK);
    const std::optional<std::string> clockOfMaster = ReadClock();
    m_camera.SetClock("Slave", CLOCK);
    const std::optional<std::string> clockOfSlave = ReadClock();
    m_camera.SetClock("Slave", OTHER_CLOCK);
    const std::optional<std::string> otherClock = ReadClock();

    EXPECT_THAT(clockOfMaster, Optional(Not(IsEmpty())));
    EXPECT_EQ(clockOfSlave, clockOfMaster);
    EXPECT_THAT(otherClock, Optional(Not(IsEmpty())));
    EXPECT_NE(otherClock, clockOfMaster);
}

TEST_F(CClockSyncTest, shouldNameNoClockUntilCameraFollowsOne)
{
    EXPECT_EQ(ReadClock(), std::nullopt);
    for (const std::string sStatus : {"Listening", "PreMaster", "Uncalibrated"})
    {
        m_camera.SetClock(sStatus, CLOCK);
        EXPECT_EQ(ReadClock(), std::nullopt) << sStatus;
    }

    m_camera.SetClock("Slave", CLOCK);
    EXPECT_NE(ReadClock(), std::nullopt);

    m_camera.SetClock("Listening", CLOCK);
    EXPECT_EQ(ReadClock(), std::nullopt);
}

/**
 * @brief Fixture whose parameter is how often the camera still answers before its cable is pulled out.
 */
class CInterruptedClockTest : public CClockSyncTest, public testing::WithParamInterface<int>
{
};

TEST_P(CInterruptedClockTest, shouldGiveUpWithinOneSecond)
{
    m_camera.SetClock("Slave", CLOCK);
    m_camera.StopAnswering(GetParam());

    ExpectFailed(m_pConnection->ReadClock(), CameraFailureKind::TimedOut, "The camera does not answer.");

    EXPECT_LT(m_camera.GetTimeWaited(), std::chrono::seconds{1});
}

// It takes four answers to name a clock. The test of all calls below leaves out even the first.
INSTANTIATE_TEST_SUITE_P(EachAnswer, CInterruptedClockTest, testing::Range(1, 4));

TEST_F(CConnectedCameraTest, shouldHaveLostNoImageBeforeFirstStart)
{
    ExpectLost(0);
}

TEST_F(CConnectedCameraTest, shouldRecognizeTimeoutsOfSdk)
{
    std::function<void()> giveUp = [] { throw TIMEOUT_EXCEPTION("the time is over"); };
    m_camera.SetOnWrite("Gain", [&giveUp] { giveUp(); });
    ExpectFailed(m_pConnection->WriteValue(CameraValueId::GainDb, 5), CameraFailureKind::TimedOut, "the time is over");

    giveUp = [] { throw StApi::CStGenTLErrorException(STGENTL_NAMESPACE::GC_ERR_TIMEOUT, "GCWritePort", "nothing came back", __FILE__, __LINE__, "GenTLErrorException"); };
    ExpectFailed(m_pConnection->WriteValue(CameraValueId::GainDb, 5), CameraFailureKind::TimedOut, "nothing came back");
}

TEST_F(CConnectedCameraTest, shouldNotTakeOtherErrorOfSdkForTimeout)
{
    m_camera.SetOnWrite("Gain", [] { throw StApi::CStGenTLErrorException(STGENTL_NAMESPACE::GC_ERR_ACCESS_DENIED, "GCWritePort", "another program controls the camera", __FILE__, __LINE__, "GenTLErrorException"); });

    ExpectFailed(m_pConnection->WriteValue(CameraValueId::GainDb, 5), CameraFailureKind::Failed, "another program controls the camera");
}

/**
 * @brief Something that the camera has to answer.
 */
struct CameraCall
{
    std::string sName;                                                              ///< Name for the test
    std::function<std::expected<void, CameraFailure>(CCameraConnection&)> function; ///< Asks the camera and returns only the failure
};

static void PrintTo(const CameraCall& call, std::ostream* pStream)
{
    *pStream << call.sName;
}

/**
 * @brief Drop what the camera answered.
 * @param result What the connection returned
 * @return Nothing, or the failure
 */
template <typename Value>
static std::expected<void, CameraFailure> DropValue(const std::expected<Value, CameraFailure>& result)
{
    return result.transform([](const Value&) {});
}

static CameraCall ReadsValue(const std::string& sName, CameraValueId id)
{
    return {"Read" + sName, [id](CCameraConnection& connection) { return DropValue(connection.ReadValue(id)); }};
}

static CameraCall WritesValue(const std::string& sName, CameraValueId id)
{
    return {"Write" + sName, [id](CCameraConnection& connection) { return connection.WriteValue(id, 5); }};
}

/**
 * @brief Fixture whose parameter asks for something that a camera without a cable cannot answer.
 */
class CSilentCameraTest : public CConnectedCameraTest, public testing::WithParamInterface<CameraCall>
{
};

TEST_P(CSilentCameraTest, shouldGiveUpWithinOneSecond)
{
    m_camera.StopAnswering();

    ExpectFailed(GetParam().function(*m_pConnection), CameraFailureKind::TimedOut, "The camera does not answer.");

    EXPECT_GT(m_camera.GetTimeWaited(), std::chrono::seconds{0});
    EXPECT_LT(m_camera.GetTimeWaited(), std::chrono::seconds{1});
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_P(CSilentCameraTest, shouldSucceedWhenCameraAnswers)
{
    EXPECT_TRUE(GetParam().function(*m_pConnection));
}

INSTANTIATE_TEST_SUITE_P(EachCall, CSilentCameraTest,
                         testing::Values(ReadsValue("Exposure", CameraValueId::ExposureMs),
                                         ReadsValue("Gain", CameraValueId::GainDb),
                                         ReadsValue("FrameRate", CameraValueId::FrameRate),
                                         ReadsValue("Red", CameraValueId::BalanceRed),
                                         ReadsValue("Blue", CameraValueId::BalanceBlue),
                                         WritesValue("Exposure", CameraValueId::ExposureMs),
                                         WritesValue("Gain", CameraValueId::GainDb),
                                         WritesValue("FrameRate", CameraValueId::FrameRate),
                                         WritesValue("Red", CameraValueId::BalanceRed),
                                         WritesValue("Blue", CameraValueId::BalanceBlue),
                                         CameraCall{"StartWhiteBalance", [](CCameraConnection& connection) { return connection.StartWhiteBalance(); }},
                                         CameraCall{"IsWhiteBalanceRunning", [](CCameraConnection& connection) { return DropValue(connection.IsWhiteBalanceRunning()); }},
                                         CameraCall{"StopWhiteBalance", [](CCameraConnection& connection) { return connection.StopWhiteBalance(); }},
                                         CameraCall{"ReadTrigger", [](CCameraConnection& connection) { return DropValue(connection.ReadTrigger()); }},
                                         CameraCall{"WriteTrigger", [](CCameraConnection& connection) { return connection.WriteTrigger({.sMode = TRIGGER_MODE_OFF, .sSource = "Line0"}, false); }},
                                         CameraCall{"WriteTriggerWithKeys", [](CCameraConnection& connection) { return connection.WriteTrigger({.sMode = TRIGGER_MODE_OFF, .sSource = "Line0"}, true); }},
                                         CameraCall{"ReadClockSync", [](CCameraConnection& connection) { return DropValue(connection.ReadClockSync()); }},
                                         CameraCall{"WriteClockSync", [](CCameraConnection& connection) { return connection.WriteClockSync(true); }},
                                         CameraCall{"ReadClock", [](CCameraConnection& connection) { return DropValue(connection.ReadClock()); }},
                                         CameraCall{"StartContinuous", [](CCameraConnection& connection) { return connection.Start(CaptureMode::Continuous, [](const GrabbedFrame&) {}); }},
                                         CameraCall{"StartOnRequest", [](CCameraConnection& connection) { return connection.Start(CaptureMode::OnRequest, {}); }},
                                         CameraCall{"StartOnSignal", [](CCameraConnection& connection) { return connection.Start(CaptureMode::OnSignal, {}); }}),
                         [](const testing::TestParamInfo<CameraCall>& info) { return info.param.sName; });

/**
 * @brief Fixture with a camera that captures when it is asked to.
 */
class CCaptureOnRequestTest : public CConnectedCameraTest
{
protected:
    void SetUp() override
    {
        CConnectedCameraTest::SetUp();
        ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));
    }

    /**
     * @brief Expect that the next image is there already and holds a certain frame.
     * @param frameID Number of the frame
     */
    void ExpectFrame(uint8_t frameID) const
    {
        const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});
        ASSERT_TRUE(frame);
        EXPECT_THAT(GetValues(frame->image), Each(frameID));
    }

    /**
     * @brief Expect that no image is there.
     */
    void ExpectNoFrame() const
    {
        const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});
        ASSERT_FALSE(frame);
        EXPECT_EQ(frame.error().kind, CameraFailureKind::TimedOut);
    }
};

TEST_F(CCaptureOnRequestTest, shouldMakeCameraWaitForSoftwareTrigger)
{
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SOURCE), TRIGGER_SOURCE_SOFTWARE);
    EXPECT_FALSE(m_camera.IsExecuted(TRIGGER_SOFTWARE));
    EXPECT_TRUE(m_camera.IsReceiving());
}

TEST_F(CCaptureOnRequestTest, shouldDropImagesFromBeforeRequest)
{
    m_camera.SetOnWrite(TRIGGER_SOFTWARE, [this] { m_camera.DeliverImage(3, StApi::StPFNC_Mono8); });
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);

    ASSERT_TRUE(m_pConnection->Trigger());

    ExpectFrame(3);
    ExpectNoFrame();
}

TEST_F(CCaptureOnRequestTest, shouldDropImageThatIsStillConvertedWhenAskedAgain)
{
    bool bAsked = false;
    m_camera.SetOnImageRead([this, &bAsked] {
        if (!std::exchange(bAsked, true))
        {
            EXPECT_TRUE(m_pConnection->Trigger());
        }
    });
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    ASSERT_TRUE(bAsked);
    ExpectNoFrame();

    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);
    ExpectFrame(2);
}

TEST_F(CCaptureOnRequestTest, shouldNotCountImagesDroppedByRequestAsLost)
{
    m_camera.SetOnWrite(TRIGGER_SOFTWARE, [this] { m_camera.DeliverImage(4, StApi::StPFNC_Mono8); });
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(3, StApi::StPFNC_Mono8);

    ASSERT_TRUE(m_pConnection->Trigger());

    ExpectFrame(4);
    ExpectLost(0);
}

TEST_F(CCaptureOnRequestTest, shouldReceiveOneImageAfterAnother)
{
    uint8_t frameID = 0;
    m_camera.SetOnWrite(TRIGGER_SOFTWARE, [this, &frameID] { m_camera.DeliverImage(++frameID, StApi::StPFNC_Mono8); });

    for (const uint8_t expectedID : {1, 2, 3})
    {
        ASSERT_TRUE(m_pConnection->Trigger());
        ExpectFrame(expectedID);
    }
}

TEST_F(CCaptureOnRequestTest, shouldWaitUntilImageComes)
{
    ASSERT_TRUE(m_pConnection->Trigger());
    const std::jthread sdkThread{[this] {
        std::this_thread::sleep_for(SHORT_TIMEOUT);
        m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    }};

    EXPECT_TRUE(m_pConnection->WaitForImage(LONG_TIMEOUT));
}

TEST_F(CCaptureOnRequestTest, shouldGiveUpWhenNoImageComes)
{
    ASSERT_TRUE(m_pConnection->Trigger());

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(SHORT_TIMEOUT);

    ASSERT_FALSE(frame);
    EXPECT_EQ(frame.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(frame.error().sCause, HasSubstr("50"));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CCaptureOnRequestTest, shouldReportFailedRequest)
{
    m_camera.LockSetting(TRIGGER_SOFTWARE);

    const std::expected<void, CameraFailure> requested = m_pConnection->Trigger();

    ASSERT_FALSE(requested);
    EXPECT_EQ(requested.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(requested.error().sCause, HasSubstr("not writable"));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CCaptureOnRequestTest, shouldReportRequestWithoutAnswer)
{
    m_camera.StopAnswering();

    ExpectFailed(m_pConnection->Trigger(), CameraFailureKind::TimedOut, "The camera does not answer.");

    EXPECT_LT(m_camera.GetTimeWaited(), std::chrono::seconds{1});
}

TEST_F(CCaptureOnRequestTest, shouldKeepPositionOfEachPixel)
{
    std::vector<uint8_t> pixels(IMAGE_WIDTH * IMAGE_HEIGHT);
    std::iota(pixels.begin(), pixels.end(), uint8_t{0});
    m_camera.DeliverPixels(pixels, StApi::StPFNC_Mono8);

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(frame);
    ASSERT_EQ(frame->image.size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_EQ(frame->image.at<uint8_t>(0, 1), 1);
    EXPECT_EQ(frame->image.at<uint8_t>(1, 0), IMAGE_WIDTH);
    EXPECT_EQ(frame->image.at<uint8_t>(IMAGE_HEIGHT - 1, IMAGE_WIDTH - 1), IMAGE_WIDTH * IMAGE_HEIGHT - 1);
}

TEST_F(CCaptureOnRequestTest, shouldShowRedSceneAsRed)
{
    std::vector<uint8_t> pixels(IMAGE_WIDTH * IMAGE_HEIGHT);
    for (size_t row = 0; row < IMAGE_HEIGHT; row += 2)
    {
        for (size_t column = 0; column < IMAGE_WIDTH; column += 2)
        {
            pixels.at(row * IMAGE_WIDTH + column) = 200;
        }
    }
    m_camera.DeliverPixels(pixels, StApi::StPFNC_BayerRG8);

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(frame);
    ASSERT_EQ(frame->image.type(), CV_8UC3);
    ASSERT_EQ(frame->image.size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_THAT(std::vector<cv::Vec3b>(frame->image.reshape(3, 1)), Each(cv::Vec3b(0, 0, 200))); // blue, green, red
}

TEST_F(CCaptureOnRequestTest, shouldReportImageThatCannotBeConverted)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono32);

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(LONG_TIMEOUT);

    ASSERT_FALSE(frame);
    EXPECT_EQ(frame.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(frame.error().sCause, HasSubstr("Mono32"));
}

/**
 * @brief Format in which a camera sends an image, and the image that comes out of it.
 */
struct ReceivedFormat
{
    std::string sName;                                   ///< Name of the format of the camera
    StApi::EStPixelFormatNamingConvention_t pixelFormat; ///< Format of the camera
    int iType;                                           ///< Type of the matrix
    int iValue;                                          ///< Value of each channel when all bytes of the camera are 1
};

static void PrintTo(const ReceivedFormat& format, std::ostream* pStream)
{
    *pStream << format.sName;
}

class CReceivedFormatTest : public CCaptureOnRequestTest, public testing::WithParamInterface<ReceivedFormat>
{
};

TEST_P(CReceivedFormatTest, shouldConvertToEightBits)
{
    m_camera.DeliverImage(1, GetParam().pixelFormat);

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->image.type(), GetParam().iType);
    EXPECT_EQ(frame->image.size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_THAT(GetValues(frame->image), Each(GetParam().iValue));
}

// Two bytes that are 1 make the value 257, of which the highest 8 bits of the format stay.
INSTANTIATE_TEST_SUITE_P(EachFormat, CReceivedFormatTest,
                         testing::Values(ReceivedFormat{"Mono8", StApi::StPFNC_Mono8, CV_8UC1, 1},
                                         ReceivedFormat{"Mono10", StApi::StPFNC_Mono10, CV_8UC1, 257 >> 2},
                                         ReceivedFormat{"Mono12", StApi::StPFNC_Mono12, CV_8UC1, 257 >> 4},
                                         ReceivedFormat{"Mono16", StApi::StPFNC_Mono16, CV_8UC1, 257 >> 8},
                                         ReceivedFormat{"BayerRG8", StApi::StPFNC_BayerRG8, CV_8UC3, 1},
                                         ReceivedFormat{"BayerGB12", StApi::StPFNC_BayerGB12, CV_8UC3, 257 >> 4},
                                         ReceivedFormat{"RGB8", StApi::StPFNC_RGB8, CV_8UC3, 1}));

TEST_F(CCaptureOnRequestTest, shouldKeepOnlyNewestImage)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(3, StApi::StPFNC_Mono8);

    ExpectFrame(3);
    ExpectNoFrame();
}

TEST_F(CCaptureOnRequestTest, shouldTellWhenImageWasCapturedAndReceived)
{
    const std::chrono::steady_clock::time_point before = std::chrono::steady_clock::now();
    m_camera.DeliverImage(7, StApi::StPFNC_Mono8);
    const std::chrono::steady_clock::time_point after = std::chrono::steady_clock::now();

    const std::expected<GrabbedFrame, CameraFailure> frame = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->timestampNs, 7 * FRAME_INTERVAL_NS);
    EXPECT_GE(frame->receivedAt, before);
    EXPECT_LE(frame->receivedAt, after);
}

TEST_F(CCaptureOnRequestTest, shouldDropWaitingImageWhenStartedAgain)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);

    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));

    ExpectNoFrame();
}

/**
 * @brief Fixture with a camera that captures when a signal comes.
 */
class CCaptureOnSignalTest : public CCaptureOnRequestTest
{
protected:
    void SetUp() override
    {
        CConnectedCameraTest::SetUp();
        ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnSignal, {}));
    }
};

TEST_F(CCaptureOnSignalTest, shouldMakeCameraWaitForSignalWithOurKeys)
{
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SOURCE), "Action0");
    for (const SignalKey& key : SIGNAL_KEYS)
    {
        EXPECT_EQ(m_camera.GetSetting(std::string{key.pszNode} + "Register"), std::to_string(key.value)) << key.pszNode;
    }
    EXPECT_TRUE(m_camera.IsReceiving());
}

TEST_F(CCaptureOnSignalTest, shouldHandOutImageOfEachSignal)
{
    for (const uint8_t frameID : {1, 2})
    {
        ExpectNoFrame();
        m_camera.DeliverImage(frameID, StApi::StPFNC_Mono8);
        ExpectFrame(frameID);
    }
    ExpectLost(0);
}

TEST_F(CCaptureOnSignalTest, shouldReportKeyThatCameraRejects)
{
    m_camera.LockSetting("ActionGroupKeyRegister");

    ExpectFailed(m_pConnection->Start(CaptureMode::OnSignal, {}), CameraFailureKind::Failed, "ActionGroupKey");

    EXPECT_FALSE(m_camera.IsReceiving());
}

/**
 * @brief Fixture with a camera that captures one image after another.
 */
class CContinuousCaptureTest : public CCaptureOnRequestTest
{
protected:
    void SetUp() override
    {
        CConnectedCameraTest::SetUp();
        ASSERT_TRUE(StartContinuous());
    }

    /**
     * @brief Make the camera capture one image after another, which are added to `m_frames`.
     * @return What the connection returned
     */
    std::expected<void, CameraFailure> StartContinuous()
    {
        return m_pConnection->Start(CaptureMode::Continuous, [this](const GrabbedFrame& frame) { m_frames.push_back(frame); });
    }

    /**
     * @brief Let images of the camera arrive one after another.
     * @param frameIDs Their numbers, each below 255
     */
    void DeliverImages(const std::vector<uint64_t>& frameIDs)
    {
        for (const uint64_t frameID : frameIDs)
        {
            m_camera.DeliverImage(frameID, StApi::StPFNC_Mono8);
        }
    }

    std::vector<GrabbedFrame> m_frames;
};

TEST_F(CContinuousCaptureTest, shouldMakeCameraCaptureOnItsOwn)
{
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_OFF);
    EXPECT_TRUE(m_camera.IsReceiving());

    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));
    ASSERT_TRUE(StartContinuous());

    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_OFF);
    EXPECT_TRUE(m_camera.IsReceiving());
}

TEST_F(CContinuousCaptureTest, shouldHandOutEveryImage)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_BayerRG8);

    ASSERT_THAT(m_frames, SizeIs(2));
    EXPECT_EQ(m_frames.at(0).image.type(), CV_8UC1);
    EXPECT_THAT(GetValues(m_frames.at(0).image), Each(1));
    EXPECT_EQ(m_frames.at(0).timestampNs, 1 * FRAME_INTERVAL_NS);
    EXPECT_EQ(m_frames.at(1).image.type(), CV_8UC3);
    EXPECT_THAT(GetValues(m_frames.at(1).image), Each(2));
    EXPECT_EQ(m_frames.at(1).timestampNs, 2 * FRAME_INTERVAL_NS);
    ExpectNoFrame();
}

TEST_F(CContinuousCaptureTest, shouldLogImageThatCannotBeConverted)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono32);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);

    EXPECT_THAT(m_frames, SizeIs(1));
    EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[error] [" + m_known.sName + "] "), HasSubstr("Mono32"))).Times(1));
}

/**
 * @brief Fixture with a camera that captures one image after another until it changes to another mode, which is the parameter.
 */
class CModeChangeTest : public CContinuousCaptureTest, public testing::WithParamInterface<CaptureMode>
{
};

TEST_P(CModeChangeTest, shouldHandOutNoImageAfterModeChange)
{
    ASSERT_TRUE(m_pConnection->Start(GetParam(), {}));
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);

    EXPECT_THAT(m_frames, IsEmpty());
    ExpectFrame(1);
}

TEST_P(CModeChangeTest, shouldNotHandOutImageThatWaitedInOtherMode)
{
    ASSERT_TRUE(m_pConnection->Start(GetParam(), {}));
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);

    ASSERT_TRUE(StartContinuous());
    EXPECT_THAT(m_frames, IsEmpty());

    ASSERT_TRUE(m_pConnection->Start(GetParam(), {}));
    ExpectNoFrame();
}

TEST_P(CModeChangeTest, shouldDropImageThatComesDuringModeChange)
{
    m_camera.SetOnWrite(TRIGGER_MODE, [this] { m_camera.DeliverImage(1, StApi::StPFNC_Mono8); });

    ASSERT_TRUE(m_pConnection->Start(GetParam(), {}));

    EXPECT_THAT(m_frames, IsEmpty());
    ExpectNoFrame();
}

TEST_P(CModeChangeTest, shouldDropImageThatIsConvertedUntilModeHasChanged)
{
    std::latch converting{1};
    std::latch modeChanged{1};
    std::once_flag firstRead;
    m_camera.SetOnImageRead([&converting, &modeChanged, &firstRead] {
        std::call_once(firstRead, [&converting, &modeChanged] {
            converting.count_down();
            modeChanged.wait();
        });
    });
    std::jthread sdkThread;
    m_camera.SetOnWrite(TRIGGER_MODE, [this, &sdkThread, &converting] {
        // Selecting the trigger also counts as a change of its mode, so this runs more than once.
        if (!sdkThread.joinable())
        {
            sdkThread = std::jthread{[this] { m_camera.DeliverImage(1, StApi::StPFNC_Mono8); }};
            converting.wait();
        }
    });

    const std::expected<void, CameraFailure> started = m_pConnection->Start(GetParam(), {});
    modeChanged.count_down();
    sdkThread.join();

    ASSERT_TRUE(started);
    EXPECT_THAT(m_frames, IsEmpty());
    ExpectNoFrame();
}

INSTANTIATE_TEST_SUITE_P(EachMode, CModeChangeTest, testing::Values(CaptureMode::OnRequest, CaptureMode::OnSignal));

TEST_F(CContinuousCaptureTest, shouldWaitForRunningHandlerBeforeModeChanges)
{
    std::promise<void> handlerStarted;
    std::atomic<bool> bHandlerEnded = false;
    ASSERT_TRUE(m_pConnection->Start(CaptureMode::Continuous, [&handlerStarted, &bHandlerEnded](const GrabbedFrame&) {
        handlerStarted.set_value();
        std::this_thread::sleep_for(SHORT_TIMEOUT);
        bHandlerEnded = true;
    }));
    const std::jthread sdkThread{[this] { m_camera.DeliverImage(1, StApi::StPFNC_Mono8); }};
    handlerStarted.get_future().wait();

    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));

    EXPECT_TRUE(bHandlerEnded);
}

TEST_F(CContinuousCaptureTest, shouldCountGapsBetweenImageNumbersAsLostImages)
{
    DeliverImages({1, 2});
    ExpectLost(0);

    DeliverImages({5});
    ExpectLost(2);

    DeliverImages({6, 8});
    ExpectLost(3);
}

TEST_F(CContinuousCaptureTest, shouldNotCountImagesBeforeFirstOneAsLost)
{
    DeliverImages({5});

    ExpectLost(0);
}

TEST_F(CContinuousCaptureTest, shouldKeepLostImagesWhenNumbersBeginAgain)
{
    DeliverImages({250, 253, 1, 2});
    ExpectLost(2);

    DeliverImages({4});
    ExpectLost(3);
}

TEST_F(CContinuousCaptureTest, shouldKeepLostImagesWhenStartedAgain)
{
    DeliverImages({1, 4});

    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));
    DeliverImages({7});
    ExpectLost(2);

    ASSERT_TRUE(StartContinuous());
    DeliverImages({10, 12});
    ExpectLost(3);
}

TEST_F(CContinuousCaptureTest, shouldNotCompareImageThatComesDuringModeChangeWithLaterOnes)
{
    m_camera.SetOnWrite(TRIGGER_MODE, [this] { DeliverImages({2}); });
    DeliverImages({1});

    ASSERT_TRUE(m_pConnection->Start(CaptureMode::OnRequest, {}));
    DeliverImages({5});

    ExpectLost(0);
}

TEST_F(CContinuousCaptureTest, shouldNotCountImageThatCannotBeConvertedAsLost)
{
    DeliverImages({1});
    m_camera.DeliverImage(2, StApi::StPFNC_Mono32);
    DeliverImages({3});

    EXPECT_THAT(m_frames, SizeIs(2));
    ExpectLost(0);
}

TEST_F(CContinuousCaptureTest, shouldTellLostImagesWhileOthersCome)
{
    constexpr uint64_t LOST_COUNT = 100;
    const std::future<void> delivery = std::async(std::launch::async, [this] {
        for (uint64_t i = 0; i <= LOST_COUNT; ++i)
        {
            DeliverImages({1 + 2 * i});
        }
    });

    uint64_t lastCount = 0;
    while (delivery.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
    {
        const std::expected<uint64_t, CameraFailure> count = m_pConnection->ReadLostFrameCount();
        ASSERT_TRUE(count);
        ASSERT_GE(*count, lastCount);
        lastCount = *count;
    }

    ExpectLost(LOST_COUNT);
}

/**
 * @brief Fixture whose parameter is the way in which a capture starts.
 */
class CCaptureStartTest : public CConnectedCameraTest, public testing::WithParamInterface<CaptureMode>
{
protected:
    /**
     * @brief Expect that the capture does not start, and that only the caller learns why.
     * @param sCause Part of the cause that the caller learns
     */
    void ExpectNoStart(const std::string& sCause) const
    {
        const std::expected<void, CameraFailure> started = m_pConnection->Start(GetParam(), [](const GrabbedFrame&) {});

        ASSERT_FALSE(started);
        EXPECT_EQ(started.error().kind, CameraFailureKind::Failed);
        EXPECT_THAT(started.error().sCause, HasSubstr(sCause));
        EXPECT_FALSE(m_camera.IsReceiving());
        EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
    }
};

TEST_P(CCaptureStartTest, shouldReportTriggerThatCannotBeSet)
{
    m_camera.LockSetting(TRIGGER_MODE);

    ExpectNoStart("Cannot set TriggerMode to ");
}

TEST_P(CCaptureStartTest, shouldReportCameraThatCannotStart)
{
    m_camera.RefuseToStart("the camera is asleep");

    ExpectNoStart("the camera is asleep");
}

TEST_P(CCaptureStartTest, shouldHandOutNoImageAfterFailedStart)
{
    int iFrames = 0;
    m_camera.RefuseToStart("the camera is asleep");
    // The computer goes on receiving, because it cannot stop either.
    m_camera.FailToStopReceivingOnce("the network is down");
    ASSERT_FALSE(m_pConnection->Start(GetParam(), [&iFrames](const GrabbedFrame&) { ++iFrames; }));
    ASSERT_TRUE(m_camera.IsReceiving());

    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);

    EXPECT_EQ(iFrames, 0);
    ExpectFailed(m_pConnection->WaitForImage(std::chrono::milliseconds{0}), CameraFailureKind::TimedOut, "No image came");
}

INSTANTIATE_TEST_SUITE_P(EachMode, CCaptureStartTest, testing::Values(CaptureMode::Continuous, CaptureMode::OnRequest, CaptureMode::OnSignal));

TEST(CameraConnectionTriggerTest, shouldReportCameraWithoutSoftwareTrigger)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress, TRIGGER_SOFTWARE};
    CFakeSystem system{camera};
    CCameraHub hub{log.GetLogger()};
    const OpenedConnection connection = hub.Open(known.sSerialNumber, SHORT_TIMEOUT, {});
    ASSERT_TRUE(connection);

    const std::expected<void, CameraFailure> started = (*connection)->Start(CaptureMode::OnRequest, {});

    ASSERT_FALSE(started);
    EXPECT_EQ(started.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(started.error().sCause, HasSubstr(TRIGGER_SOFTWARE));
    EXPECT_FALSE(camera.IsReceiving());
}

TEST_F(CCaptureOnRequestTest, shouldDisconnectWhenDestroyed)
{
    m_pConnection.reset();

    EXPECT_FALSE(m_camera.IsReceiving());
    EXPECT_FALSE(m_camera.IsConnected());
    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CCaptureOnRequestTest, shouldDisconnectCameraThatDoesNotAnswer)
{
    m_camera.RefuseToStop("the camera is asleep");

    m_pConnection.reset();

    EXPECT_FALSE(m_camera.IsReceiving());
    EXPECT_FALSE(m_camera.IsConnected());
}
