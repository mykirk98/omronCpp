#include "GigECamera.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <ostream>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraFailure.h"
#include "CapturedLog.h"
#include "FakeCamera.h"
#include "ThreadSafeQueue.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::HasSubstr;
using testing::Not;
using testing::StartsWith;

/**
 * @brief Fixture with a camera that is connected to a simulated device.
 */
class CGigECameraTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_camera.SetFrameQueue(m_pFrameQueue);
        ASSERT_TRUE(m_camera.Initialize(m_device.GetInterface(), 0));
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    CGigECamera m_camera{"", m_log.GetLogger()};
};

TEST_F(CGigECameraTest, shouldIdentifyConnectedCamera)
{
    EXPECT_EQ(m_camera.GetSerialNumber(), m_known.sSerialNumber);
    EXPECT_EQ(m_camera.GetUserDefinedName(), m_known.sName);
    EXPECT_EQ(m_device.GetSetting(GEV_DEVICE_IP_ADDRESS), m_known.sAddress);
}

TEST_F(CGigECameraTest, shouldCaptureOnlyWhenTriggered)
{
    EXPECT_EQ(m_device.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_device.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
    EXPECT_EQ(m_device.GetSetting(TRIGGER_SOURCE), TRIGGER_SOURCE_SOFTWARE);
    EXPECT_FALSE(m_device.IsExecuted(TRIGGER_SOFTWARE));

    m_camera.ExecuteTrigger();

    EXPECT_TRUE(m_device.IsExecuted(TRIGGER_SOFTWARE));
}

TEST_F(CGigECameraTest, shouldQueueReceivedFrame)
{
    m_device.DeliverImage(7, StApi::StPFNC_Mono8);

    FrameData frame;
    ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
    EXPECT_NE(frame.pImage, nullptr);
    EXPECT_EQ(frame.frameID, 7U);
    EXPECT_EQ(frame.sSerialNumber, m_known.sSerialNumber);
    EXPECT_EQ(frame.sCameraName, m_known.sName);
    EXPECT_TRUE(frame.bMono);
}

TEST_F(CGigECameraTest, shouldKeepPixelsOfEachFrame)
{
    m_device.DeliverImage(1, StApi::StPFNC_Mono8);
    m_device.DeliverImage(2, StApi::StPFNC_Mono8);

    for (const uint64_t frameID : {1, 2})
    {
        FrameData frame;
        ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
        EXPECT_EQ(frame.frameID, frameID);
        EXPECT_THAT(GetPixels(*frame.pImage->GetIStImage()), Each(frameID));
    }
}

TEST_F(CGigECameraTest, shouldMarkColorFrame)
{
    m_device.DeliverImage(1, StApi::StPFNC_BayerRG8);

    FrameData frame;
    ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
    EXPECT_FALSE(frame.bMono);
}

TEST_F(CGigECameraTest, shouldIgnoreBufferWithoutImage)
{
    m_device.DeliverEmptyBuffer();

    EXPECT_TRUE(m_pFrameQueue->IsEmpty());
}

TEST_F(CGigECameraTest, shouldGiveBufferBackAfterEachEvent)
{
    m_device.DeliverImage(1, StApi::StPFNC_Mono8);
    EXPECT_EQ(m_device.GetBuffersInUse(), 0);

    m_device.DeliverEmptyBuffer();
    EXPECT_EQ(m_device.GetBuffersInUse(), 0);
}

TEST_F(CGigECameraTest, shouldLogConnectionAndCaptureAsInfo)
{
    ASSERT_TRUE(m_camera.StartAcquisition());
    m_camera.StopAcquisition();

    const std::vector<std::string> lines = m_log.GetLines();
    EXPECT_THAT(lines, Each(StartsWith("[info] ")));
    EXPECT_THAT(lines, Contains("[info] Device 0 : Fake camera connecting..."));
    EXPECT_THAT(lines, Contains("[info] [" + m_known.sName + "] initialized successfully."));
    EXPECT_THAT(lines, Contains("[info] [" + m_known.sName + "] Acquisition started successfully."));
    EXPECT_THAT(lines, Contains("[info] [" + m_known.sName + "] Acquisition stopped successfully."));
}

TEST_F(CGigECameraTest, shouldReportFailedConnectionOnlyToCaller)
{
    {
        CGigECamera secondCamera{"", m_log.GetLogger()};

        const std::expected<void, CameraFailure> connected = secondCamera.Initialize(m_device.GetInterface(), 0);

        ASSERT_FALSE(connected);
        EXPECT_EQ(connected.error().kind, CameraFailureKind::Failed);
        EXPECT_THAT(connected.error().sCause, HasSubstr("only one connection"));
    }

    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigECameraTest, shouldReportFailedStartOnlyToCaller)
{
    m_device.RefuseToStart("the camera is asleep");

    const std::expected<void, std::string> started = m_camera.StartAcquisition();

    ASSERT_FALSE(started);
    EXPECT_THAT(started.error(), HasSubstr("the camera is asleep"));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigECameraTest, shouldStopReceivingWhenCameraCannotStart)
{
    m_device.RefuseToStart("the camera is asleep");
    m_device.RefuseToStop("the camera is asleep");

    EXPECT_FALSE(m_camera.StartAcquisition());
    EXPECT_FALSE(m_device.IsReceiving());

    m_camera.StopAcquisition();
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigECameraTest, shouldKeepCapturingWhenStartedAgain)
{
    ASSERT_TRUE(m_camera.StartAcquisition());

    EXPECT_FALSE(m_camera.StartAcquisition());

    EXPECT_TRUE(m_device.IsReceiving());
}

TEST_F(CGigECameraTest, shouldCaptureAgainAfterStop)
{
    for (int i = 0; i < 2; ++i)
    {
        ASSERT_TRUE(m_camera.StartAcquisition());
        EXPECT_TRUE(m_device.IsReceiving());
        m_camera.StopAcquisition();
        EXPECT_FALSE(m_device.IsReceiving());
    }

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(2));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigECameraTest, shouldStopReceivingAtSecondAttempt)
{
    ASSERT_TRUE(m_camera.StartAcquisition());
    m_device.FailToStopReceivingOnce("the network is down");

    m_camera.StopAcquisition();
    EXPECT_TRUE(m_device.IsReceiving());
    EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[warning] "), HasSubstr("the network is down"))).Times(1));
    EXPECT_THAT(m_log.GetLines(), Not(Contains(HasSubstr("Acquisition stopped"))));

    m_camera.StopAcquisition();
    EXPECT_FALSE(m_device.IsReceiving());
    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(1));
    EXPECT_TRUE(m_camera.StartAcquisition());
}

TEST_F(CGigECameraTest, shouldNotStopCameraThatIsNotCapturing)
{
    const std::vector<std::string> linesBefore = m_log.GetLines();

    m_camera.StopAcquisition();

    EXPECT_EQ(m_log.GetLines(), linesBefore);
}

TEST_F(CGigECameraTest, shouldWarnWhenCaptureCannotBeStopped)
{
    ASSERT_TRUE(m_camera.StartAcquisition());
    m_device.RefuseToStop("the camera is asleep");

    m_camera.StopAcquisition();

    EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[warning] "), HasSubstr("the camera is asleep"))).Times(1));
    EXPECT_THAT(m_log.GetLines(), Not(Contains(HasSubstr("Acquisition stopped"))));
    EXPECT_FALSE(m_device.IsReceiving());
}

TEST_F(CGigECameraTest, shouldWarnAboutBufferWithoutImage)
{
    m_device.DeliverEmptyBuffer();

    EXPECT_THAT(m_log.GetLines(), Contains("[warning] [" + m_known.sName + "] No image present in the buffer."));
}

TEST_F(CGigECameraTest, shouldLogFrameDetailsForDebugging)
{
    m_device.DeliverImage(7, StApi::StPFNC_Mono8);

    EXPECT_THAT(m_log.GetLines(), Contains(StartsWith("[debug] [" + m_known.sName + "] Block ID: 7")));
}

TEST_F(CGigECameraTest, shouldLogUnreadableImageOnce)
{
    m_device.DeliverUnreadableImage("the image is damaged");

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("the image is damaged")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Contains(StartsWith("[error] ")).Times(1));
    EXPECT_TRUE(m_pFrameQueue->IsEmpty());
}

TEST_F(CGigECameraTest, shouldQueueImageWhoseDetailsCannotBeRead)
{
    m_device.DeliverImage(1, StApi::StPFNC_CJpeg); // the SDK does not know the size of a compressed image

    EXPECT_EQ(m_pFrameQueue->Size(), 1U);
    EXPECT_THAT(m_log.GetLines(), Contains(StartsWith("[error] ")).Times(1));
}

TEST(GigECameraWithoutQueueTest, shouldReceiveImage)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress};
    CGigECamera camera{"", log.GetLogger()};
    ASSERT_TRUE(camera.Initialize(device.GetInterface(), 0));

    device.DeliverImage(1, StApi::StPFNC_Mono8);

    EXPECT_EQ(device.GetBuffersInUse(), 0);
}

/**
 * @brief Expect that a camera does not connect, and that only the caller learns why.
 * @param device Simulated device of the camera
 * @param sCause Part of the cause that the caller gets
 */
static void ExpectFailedConnection(CFakeCamera& device, const std::string& sCause)
{
    const CCapturedLog log;
    CGigECamera camera{"", log.GetLogger()};

    const std::expected<void, CameraFailure> connected = camera.Initialize(device.GetInterface(), 0);

    ASSERT_FALSE(connected);
    EXPECT_EQ(connected.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(connected.error().sCause, HasSubstr(sCause));
    EXPECT_THAT(log.GetLines(), Each(AllOf(StartsWith("[info] "), Not(HasSubstr("initialized successfully")))));
}

/**
 * @brief Fixture with a camera that is not connected yet.
 */
class CGigECameraConnectionTest : public testing::Test
{
protected:
    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    CGigECamera m_camera{"", m_log.GetLogger()};
};

TEST_F(CGigECameraConnectionTest, shouldTryAgainUntilCameraReappears)
{
    int iSearches = 0;
    m_device.SetPluggedIn(false);
    m_device.SetOnSearch([this, &iSearches] { m_device.SetPluggedIn(++iSearches == 2); });

    EXPECT_TRUE(m_camera.Initialize(m_device.GetInterface(), 0));

    EXPECT_EQ(iSearches, 2);
    EXPECT_TRUE(m_device.IsConnected());
}

TEST_F(CGigECameraConnectionTest, shouldGiveUpWhenTimeIsOver)
{
    int iSearches = 0;
    m_device.SetPluggedIn(false);
    m_device.SetOnSearch([&iSearches] { ++iSearches; });

    const std::expected<void, CameraFailure> connected = m_camera.Initialize(m_device.GetInterface(), 0, std::chrono::milliseconds{10});

    ASSERT_FALSE(connected);
    EXPECT_EQ(connected.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(connected.error().sCause, HasSubstr(m_known.sAddress));
    EXPECT_EQ(iSearches, 1);
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigECameraConnectionTest, shouldConnectInShortTime)
{
    EXPECT_TRUE(m_camera.Initialize(m_device.GetInterface(), 0, std::chrono::milliseconds{10}));
}

TEST_F(CGigECameraConnectionTest, shouldNotTouchCameraWhenAlreadyStopped)
{
    int iSearches = 0;
    m_device.SetOnSearch([&iSearches] { ++iSearches; });
    std::stop_source stopSource;
    stopSource.request_stop();

    const std::expected<void, CameraFailure> connected = m_camera.Initialize(m_device.GetInterface(), 0, CONNECT_TIMEOUT, stopSource.get_token());

    ASSERT_FALSE(connected);
    EXPECT_EQ(connected.error().kind, CameraFailureKind::Stopped);
    EXPECT_FALSE(m_device.IsExecuted(GEV_DEVICE_FORCE_IP));
    EXPECT_EQ(m_device.GetSetting(TRIGGER_MODE), TRIGGER_MODE_OFF);
    EXPECT_EQ(iSearches, 0);
}

TEST_F(CGigECameraConnectionTest, shouldReportStopWhenAttemptFails)
{
    CGigECamera otherProgram{"", m_log.GetLogger()};
    ASSERT_TRUE(otherProgram.Initialize(m_device.GetInterface(), 0, std::chrono::milliseconds{10}));
    std::stop_source stopSource;
    m_device.SetOnSearch([&stopSource] { stopSource.request_stop(); });

    const std::expected<void, CameraFailure> connected = m_camera.Initialize(m_device.GetInterface(), 0, CONNECT_TIMEOUT, stopSource.get_token());

    ASSERT_FALSE(connected);
    EXPECT_EQ(connected.error().kind, CameraFailureKind::Stopped);
}

/**
 * @brief Fixture whose parameter tells whether the attempt finds the camera.
 */
class CGigECameraStopTest : public CGigECameraConnectionTest, public testing::WithParamInterface<bool>
{
};

TEST_P(CGigECameraStopTest, shouldEndWithAttemptUnderWay)
{
    int iSearches = 0;
    std::stop_source stopSource;
    m_device.SetPluggedIn(GetParam());
    m_device.SetOnSearch([&iSearches, &stopSource] {
        ++iSearches;
        stopSource.request_stop();
    });

    const std::expected<void, CameraFailure> connected = m_camera.Initialize(m_device.GetInterface(), 0, CONNECT_TIMEOUT, stopSource.get_token());

    ASSERT_FALSE(connected);
    EXPECT_EQ(connected.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(iSearches, 1);
    EXPECT_FALSE(m_device.IsConnected());
    EXPECT_EQ(m_device.GetSetting(TRIGGER_MODE), TRIGGER_MODE_OFF);
}

INSTANTIATE_TEST_SUITE_P(FoundOrNot, CGigECameraStopTest, testing::Bool());

// A connection waits a second before each attempt. Many of them in a row tell a full pause from a shortened one, even on a busy computer.
static constexpr int CONNECTIONS = 10;
static constexpr std::chrono::seconds HALF_OF_PAUSES{5};

/**
 * @brief Try to connect to a camera that was unplugged after it was found.
 * @param timeout Time for the connection
 * @param stopToken Ends the connecting early
 * @param iSearches Goes up by one with each search for the camera
 * @return What the connection returned
 */
static std::expected<void, CameraFailure> ConnectToUnpluggedCamera(std::chrono::milliseconds timeout, const std::stop_token& stopToken, int& iSearches)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress};
    device.SetPluggedIn(false);
    device.SetOnSearch([&iSearches] { ++iSearches; });
    CGigECamera camera{"", log.GetLogger()};
    return camera.Initialize(device.GetInterface(), 0, timeout, stopToken);
}

TEST(GigECameraPauseTest, shouldNotLastLongerThanTimeLeft)
{
    int iSearches = 0;

    const std::chrono::steady_clock::time_point startedAt = std::chrono::steady_clock::now();
    for (int i = 0; i < CONNECTIONS; ++i)
    {
        const std::expected<void, CameraFailure> connected = ConnectToUnpluggedCamera(std::chrono::milliseconds{10}, {}, iSearches);
        ASSERT_FALSE(connected);
        EXPECT_EQ(connected.error().kind, CameraFailureKind::TimedOut);
    }

    EXPECT_LT(std::chrono::steady_clock::now() - startedAt, HALF_OF_PAUSES);
    EXPECT_EQ(iSearches, CONNECTIONS);
}

TEST(GigECameraPauseTest, shouldEndWithoutAttemptWhenStopped)
{
    int iSearches = 0;

    const std::chrono::steady_clock::time_point startedAt = std::chrono::steady_clock::now();
    for (int i = 0; i < CONNECTIONS; ++i)
    {
        std::stop_source stopSource;
        const std::jthread stopper{[&stopSource] {
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            stopSource.request_stop();
        }};
        const std::expected<void, CameraFailure> connected = ConnectToUnpluggedCamera(CONNECT_TIMEOUT, stopSource.get_token(), iSearches);
        ASSERT_FALSE(connected);
        EXPECT_EQ(connected.error().kind, CameraFailureKind::Stopped);
    }

    EXPECT_LT(std::chrono::steady_clock::now() - startedAt, HALF_OF_PAUSES);
    // On a busy computer, a few of the stops may come after an attempt.
    EXPECT_LT(iSearches, CONNECTIONS / 2);
}

TEST(GigECameraTriggerCommandTest, shouldNotConnectWhenCommandIsMissing)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress, TRIGGER_SOFTWARE};

    ExpectFailedConnection(device, TRIGGER_SOFTWARE);
}

/**
 * @brief Setting that makes a camera wait for software triggers.
 */
struct TriggerSetting
{
    std::string sName;  ///< Name of the node
    std::string sValue; ///< Value that the camera must take
};

static void PrintTo(const TriggerSetting& setting, std::ostream* pStream)
{
    *pStream << setting.sName;
}

class CGigECameraTriggerTest : public testing::TestWithParam<TriggerSetting>
{
protected:
    static std::string GetCause(const std::string& sDescription)
    {
        return "Cannot set " + GetParam().sName + " to " + GetParam().sValue + ": " + sDescription;
    }

    const KnownCamera m_known{GetKnownCamera()};
};

TEST_P(CGigECameraTriggerTest, shouldNotConnectWhenSettingIsReadOnly)
{
    CFakeCamera device{m_known.sSerialNumber, m_known.sHostAddress};
    device.LockSetting(GetParam().sName);

    ExpectFailedConnection(device, GetCause("Node is not writable"));
}

TEST_P(CGigECameraTriggerTest, shouldNotConnectWhenSettingIsMissing)
{
    CFakeCamera device{m_known.sSerialNumber, m_known.sHostAddress, GetParam().sName};

    ExpectFailedConnection(device, GetCause("NULL pointer"));
}

INSTANTIATE_TEST_SUITE_P(EachSetting, CGigECameraTriggerTest, testing::Values(TriggerSetting{TRIGGER_SELECTOR, TRIGGER_SELECTOR_FRAME_START}, TriggerSetting{TRIGGER_MODE, TRIGGER_MODE_ON}, TriggerSetting{TRIGGER_SOURCE, TRIGGER_SOURCE_SOFTWARE}));

/**
 * @brief Capture with a camera and destroy it, without stopping it unless told to.
 * @param device Simulated device of the camera
 * @param log Receives what the camera logs
 * @param bStop Whether to stop the camera before it is destroyed
 */
static void CaptureAndDestroy(CFakeCamera& device, const CCapturedLog& log, bool bStop)
{
    CGigECamera camera{"", log.GetLogger()};
    ASSERT_TRUE(camera.Initialize(device.GetInterface(), 0));
    ASSERT_TRUE(camera.StartAcquisition());
    if (bStop)
    {
        camera.StopAcquisition();
    }
}

class CGigECameraDestructionTest : public testing::TestWithParam<bool>
{
};

TEST_P(CGigECameraDestructionTest, shouldStopExactlyOnce)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress};

    CaptureAndDestroy(device, log, GetParam());

    EXPECT_FALSE(device.IsReceiving());
    EXPECT_THAT(log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(1));
    EXPECT_THAT(log.GetLines(), Each(StartsWith("[info] ")));
}

INSTANTIATE_TEST_SUITE_P(StoppedOrNot, CGigECameraDestructionTest, testing::Bool());

TEST(GigECameraFailedStopTest, shouldStopReceivingWhenDestroyed)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress};
    device.FailToStopReceivingOnce("the network is down");

    CaptureAndDestroy(device, log, true);

    EXPECT_FALSE(device.IsReceiving());
}
