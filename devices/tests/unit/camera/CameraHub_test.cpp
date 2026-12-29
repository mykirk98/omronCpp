#include "CameraHub.h"

#include <array>
#include <chrono>
#include <expected>
#include <functional>
#include <future>
#include <latch>
#include <map>
#include <memory>
#include <mutex>
#include <ostream>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraConnection.h"
#include "CameraFailure.h"
#include "CameraInfo.h"
#include "CameraValue.h"
#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "GrabbedFrame.h"
#include "config.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::Field;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Key;
using testing::SizeIs;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static constexpr std::chrono::seconds LONG_TIMEOUT{30};
// Shorter than the pauses while connecting, which end with the time. A camera that is there by then is still connected.
static constexpr std::chrono::milliseconds SHORT_TIMEOUT{50};
// Enough on any computer for what does not have to wait.
static constexpr std::chrono::seconds NO_WAIT{10};

using OpenedConnection = std::expected<std::unique_ptr<CCameraConnection>, CameraFailure>;

/**
 * @brief Fixture with two cameras on one network and a third one on another. `CAMERA_MAP` lists only the first.
 */
class CCameraHubFindTest : public testing::Test
{
protected:
    CCameraHubFindTest()
    {
        m_camera.AddNeighbor(m_neighbor);
    }

    /**
     * @brief Find the cameras.
     * @param timeout Time for the search
     * @return What the search returned
     */
    std::expected<HubSurvey, CameraFailure> Find(std::chrono::milliseconds timeout = LONG_TIMEOUT)
    {
        return m_hub.Find(timeout, m_stopSource.get_token());
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    const std::string m_sPortId = "[Port of " + m_known.sSerialNumber + "]";
    CFakeCamera m_neighbor{"neighbor", m_known.sHostAddress};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeCamera m_distantCamera{"distant", m_known.sHostAddress};
    CFakeCamera m_laterCamera{"later", m_known.sHostAddress}; // The system does not know its network interface at first
    CFakeSystem m_system{m_camera, m_distantCamera};
    CCameraHub m_hub{m_log.GetLogger()};
    std::stop_source m_stopSource;
};

TEST_F(CCameraHubFindTest, shouldFindEveryCameraOfEveryNetwork)
{
    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_TRUE(survey);
    EXPECT_THAT(survey->cameras, UnorderedElementsAre(FieldsAre(m_known.sSerialNumber, "Fake model", m_known.sName, m_sPortId, false),
                                                      FieldsAre("neighbor", "Fake model", "", m_sPortId, false),
                                                      FieldsAre("distant", "Fake model", "", "[Port of distant]", false)));
}

TEST_F(CCameraHubFindTest, shouldReturnEmptyListWhenThereIsNoCamera)
{
    m_camera.SetPluggedIn(false);
    m_distantCamera.SetPluggedIn(false);

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_TRUE(survey);
    EXPECT_THAT(survey->cameras, IsEmpty());
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_F(CCameraHubFindTest, shouldFindCameraThatIsPluggedInLater)
{
    m_distantCamera.SetPluggedIn(false);
    ASSERT_THAT(Find().value().cameras, SizeIs(2));

    m_distantCamera.SetPluggedIn(true);

    EXPECT_THAT(Find().value().cameras, SizeIs(3));
}

TEST_F(CCameraHubFindTest, shouldFindCameraOfNetworkInterfaceThatAppearsLater)
{
    ASSERT_THAT(Find().value().cameras, SizeIs(3));

    m_system.AddInterface(m_laterCamera);

    EXPECT_THAT(Find().value().cameras, SizeIs(4));
}

/**
 * @brief What the SDK tells about a camera, and whether that means that another program uses it.
 */
struct AccessCase
{
    STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS status; ///< What the SDK tells
    bool bInUse;                                    ///< Whether another program uses the camera
};

static void PrintTo(const AccessCase& access, std::ostream* pStream)
{
    *pStream << "access status " << access.status;
}

class CCameraHubAccessTest : public CCameraHubFindTest, public testing::WithParamInterface<AccessCase>
{
};

TEST_P(CCameraHubAccessTest, shouldTellWhetherAnotherProgramUsesCamera)
{
    m_distantCamera.SetAccessStatus(GetParam().status);

    EXPECT_THAT(Find().value().cameras, Contains(AllOf(Field(&CameraInfo::sSerialNumber, "distant"), Field(&CameraInfo::bInUse, GetParam().bInUse))));
}

// A camera without access has an address of another network, which changes when the program connects to it.
INSTANTIATE_TEST_SUITE_P(EachStatus, CCameraHubAccessTest,
                         testing::Values(AccessCase{STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_READWRITE, false},
                                         AccessCase{STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_READONLY, true},
                                         AccessCase{STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_NOACCESS, false},
                                         AccessCase{STGENTL_NAMESPACE::DEVICE_ACCESS_STATUS_BUSY, true}));

TEST_F(CCameraHubFindTest, shouldFindEachPortThatHasCameras)
{
    m_distantCamera.SetPluggedIn(false);

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_TRUE(survey);
    EXPECT_THAT(survey->ports, ElementsAre(AllOf(Field(&NetworkPort::sId, m_sPortId), Field(&NetworkPort::sName, "Port of " + m_known.sSerialNumber))));
}

TEST(CameraHubPortTest, shouldTellLinkSpeedOfEachPort)
{
    const CCapturedLog log;
    for (const OwnAddress& own : GetOwnAddresses())
    {
        SCOPED_TRACE(own.bitsPerSecond);
        CFakeCamera camera{"any", own.sAddress};
        const CFakeSystem system{camera};
        CCameraHub hub{log.GetLogger()};

        const std::expected<HubSurvey, CameraFailure> survey = hub.Find(LONG_TIMEOUT, {});

        ASSERT_TRUE(survey);
        ASSERT_THAT(survey->ports, SizeIs(1));
        EXPECT_EQ(survey->ports.front().linkBitsPerSecond.has_value(), own.bitsPerSecond != 0);
    }
}

TEST_F(CCameraHubFindTest, shouldNotCountOwnConnectionAsUseByOtherProgram)
{
    const OpenedConnection connection = m_hub.Open(m_known.sSerialNumber, SHORT_TIMEOUT, {});
    ASSERT_TRUE(connection);

    EXPECT_THAT(Find().value().cameras, Contains(AllOf(Field(&CameraInfo::sSerialNumber, m_known.sSerialNumber), Field(&CameraInfo::bInUse, false))));
    EXPECT_TRUE(m_camera.IsConnected());
}

TEST_F(CCameraHubFindTest, shouldNotTouchAnyCamera)
{
    const std::vector<std::map<std::string, std::string>> settingsBefore = {m_camera.GetSettings(), m_neighbor.GetSettings(), m_distantCamera.GetSettings()};
    ASSERT_THAT(settingsBefore, Each(Contains(Key(GEV_DEVICE_IP_ADDRESS))));

    ASSERT_TRUE(Find());

    EXPECT_THAT(settingsBefore, ElementsAre(m_camera.GetSettings(), m_neighbor.GetSettings(), m_distantCamera.GetSettings()));
    EXPECT_EQ(m_camera.GetConnectionCount(), 0);
    EXPECT_EQ(m_neighbor.GetConnectionCount(), 0);
    EXPECT_EQ(m_distantCamera.GetConnectionCount(), 0);
}

TEST_F(CCameraHubFindTest, shouldLogEachFoundCameraAsInfo)
{
    ASSERT_TRUE(Find());

    const std::vector<std::string> lines = m_log.GetLines();
    EXPECT_THAT(lines, SizeIs(3));
    EXPECT_THAT(lines, Each(AllOf(StartsWith("[info] "), HasSubstr("Fake model"))));
    EXPECT_THAT(lines, Contains(AllOf(HasSubstr(m_known.sSerialNumber), HasSubstr(m_known.sName))));
    EXPECT_THAT(lines, Contains(HasSubstr("neighbor")));
    EXPECT_THAT(lines, Contains(HasSubstr("distant")));
}

TEST_F(CCameraHubFindTest, shouldNotUseSdkWhenAlreadyStopped)
{
    int iOpenings = 0;
    m_system.SetOnOpen([&iOpenings] { ++iOpenings; });
    m_stopSource.request_stop();

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(iOpenings, 0);
}

TEST_F(CCameraHubFindTest, shouldNotSearchWhenNoTimeIsLeft)
{
    int iOpenings = 0;
    m_system.SetOnOpen([&iOpenings] { ++iOpenings; });

    const std::expected<HubSurvey, CameraFailure> survey = Find(std::chrono::milliseconds{0});

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(survey.error().sCause, HasSubstr("starting the SDK"));
    EXPECT_EQ(iOpenings, 0);
}

/**
 * @brief Fixture that counts the calls of the SDK that search the network or read a camera. Its parameter is the number of the call in which something happens.
 */
class CCameraHubFindCallTest : public CCameraHubFindTest, public testing::WithParamInterface<int>
{
protected:
    /**
     * @brief Run code in the middle of the call that the parameter names.
     * @param event Code to run
     */
    void SetEvent(const std::function<void()>& event)
    {
        const std::function<void()> onCall = [this, event] {
            if (++m_iCalls == GetParam())
            {
                event();
            }
        };
        m_system.SetOnOpen(onCall);
        for (CFakeCamera& camera : {std::ref(m_camera), std::ref(m_neighbor), std::ref(m_distantCamera)})
        {
            camera.SetOnRead(onCall);
        }
    }

    int m_iCalls{0};
};

TEST_P(CCameraHubFindCallTest, shouldEndWithCallUnderWayWhenStopped)
{
    SetEvent([this] { m_stopSource.request_stop(); });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(m_iCalls, GetParam());
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraHubFindCallTest, shouldEndWithCallUnderWayWhenTimeIsOver)
{
    // What the search is doing after each number of calls.
    constexpr std::array<const char*, 5> ACTIVITIES{"starting the SDK", "searching the networks", "reading a camera", "reading a camera", "reading a camera"};
    SetEvent([] { std::this_thread::sleep_for(2 * SHORT_TIMEOUT); });

    const std::expected<HubSurvey, CameraFailure> survey = Find(SHORT_TIMEOUT);

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::TimedOut);
    // On a busy computer, the time may be over before the call that waits.
    EXPECT_LE(m_iCalls, GetParam());
    EXPECT_THAT(survey.error().sCause, HasSubstr(ACTIVITIES.at(m_iCalls)));
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraHubFindCallTest, shouldReportFailureOfSdkOnlyToCaller)
{
    SetEvent([] { throw RUNTIME_EXCEPTION("the network is down"); });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(survey.error().sCause, HasSubstr("the network is down"));
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraHubFindCallTest, shouldNotTakeCommunicationErrorForTimeout)
{
    SetEvent([] { throw StApi::CStGenTLErrorException(STGENTL_NAMESPACE::GC_ERR_IO, "IFUpdateDeviceList", "the network is down", __FILE__, __LINE__, "GenTLErrorException"); });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Failed);
}

TEST_P(CCameraHubFindCallTest, shouldReportStopWhenStoppedCallFails)
{
    SetEvent([this] {
        m_stopSource.request_stop();
        throw RUNTIME_EXCEPTION("the network is down");
    });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Stopped);
}

// The first call searches the network, and each of the others reads one camera.
INSTANTIATE_TEST_SUITE_P(EachCall, CCameraHubFindCallTest, testing::Range(1, 5));

/**
 * @brief Fixture whose hub has already found the cameras once, so that the SDK runs.
 */
class CCameraHubLaterFindTest : public CCameraHubFindTest
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(Find());
    }

    /**
     * @brief Run code when a network is searched, and count the networks that are.
     * @param event Code to run in the search of the first network
     */
    void SetOnFirstNetwork(const std::function<void()>& event)
    {
        m_camera.SetOnSearch([this, event] {
            ++m_iNetworks;
            event();
        });
        m_distantCamera.SetOnSearch([this] { ++m_iNetworks; });
    }

    int m_iNetworks{0};
};

TEST_F(CCameraHubLaterFindTest, shouldEndWithNetworkUnderWayWhenStopped)
{
    SetOnFirstNetwork([this] { m_stopSource.request_stop(); });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(m_iNetworks, 1);
}

TEST_F(CCameraHubLaterFindTest, shouldEndWithNetworkUnderWayWhenTimeIsOver)
{
    SetOnFirstNetwork([] { std::this_thread::sleep_for(2 * SHORT_TIMEOUT); });

    const std::expected<HubSurvey, CameraFailure> survey = Find(SHORT_TIMEOUT);

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::TimedOut);
    // On a busy computer, the time may be over before the search.
    EXPECT_LE(m_iNetworks, 1);
    EXPECT_THAT(survey.error().sCause, HasSubstr(m_iNetworks == 0 ? "waiting for the SDK" : "searching the networks"));
}

TEST_F(CCameraHubLaterFindTest, shouldNotSearchWhenNoTimeIsLeft)
{
    SetOnFirstNetwork([] {});

    const std::expected<HubSurvey, CameraFailure> survey = Find(std::chrono::milliseconds{0});

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(survey.error().sCause, HasSubstr("waiting for the SDK"));
    EXPECT_EQ(m_iNetworks, 0);
}

TEST_F(CCameraHubLaterFindTest, shouldFindCamerasAgainAfterFailure)
{
    SetOnFirstNetwork([this] {
        if (m_iNetworks == 1)
        {
            throw RUNTIME_EXCEPTION("the network is down");
        }
    });

    const std::expected<HubSurvey, CameraFailure> survey = Find();

    ASSERT_FALSE(survey);
    EXPECT_EQ(survey.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(survey.error().sCause, HasSubstr("the network is down"));
    EXPECT_THAT(Find().value().cameras, SizeIs(3));
}

TEST_F(CCameraHubLaterFindTest, shouldNotConnectToCameraThatHasBeenUnpluggedSince)
{
    m_camera.SetPluggedIn(false);

    const OpenedConnection connection = m_hub.Open(m_known.sSerialNumber, SHORT_TIMEOUT, {});

    ASSERT_FALSE(connection);
    EXPECT_EQ(connection.error().kind, CameraFailureKind::TimedOut);
    EXPECT_FALSE(m_camera.IsExecuted(GEV_DEVICE_FORCE_IP));
}

TEST_F(CCameraHubLaterFindTest, shouldNotSearchNextNetworkWhenConnectingIsStopped)
{
    SetOnFirstNetwork([this] { m_stopSource.request_stop(); });

    const OpenedConnection connection = m_hub.Open("distant", LONG_TIMEOUT, m_stopSource.get_token());

    ASSERT_FALSE(connection);
    EXPECT_EQ(connection.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(m_iNetworks, 1);
}

/**
 * @brief Fixture that counts how often the hub opens the system of the SDK.
 */
class CCameraHubSystemTest : public testing::Test
{
protected:
    CCameraHubSystemTest()
    {
        m_system.SetOnOpen([this] { ++m_iOpenings; });
    }

    const CCapturedLog m_log;
    const std::string m_sHostAddress = GetKnownCamera().sHostAddress;
    CFakeCamera m_firstCamera{"first", m_sHostAddress};
    CFakeCamera m_secondCamera{"second", m_sHostAddress};
    CFakeSystem m_system{m_firstCamera, m_secondCamera};
    int m_iOpenings{0};
    std::unique_ptr<CCameraHub> m_pHub = std::make_unique<CCameraHub>(m_log.GetLogger());
};

TEST_F(CCameraHubSystemTest, shouldNotOpenSystemBeforeItIsNeeded)
{
    EXPECT_EQ(m_iOpenings, 0);
}

TEST_F(CCameraHubSystemTest, shouldKeepSystemOpenUntilDestroyed)
{
    {
        ASSERT_TRUE(m_pHub->Find(LONG_TIMEOUT, {}));
        const OpenedConnection firstConnection = m_pHub->Open("first", SHORT_TIMEOUT, {});
        ASSERT_TRUE(firstConnection);
        ASSERT_TRUE(m_pHub->Find(LONG_TIMEOUT, {}));
        const OpenedConnection secondConnection = m_pHub->Open("second", SHORT_TIMEOUT, {});
        ASSERT_TRUE(secondConnection);
        EXPECT_TRUE(m_firstCamera.IsConnected());
    }
    EXPECT_EQ(m_iOpenings, 1);
    EXPECT_TRUE(m_system.IsOpen());

    m_pHub.reset();

    EXPECT_FALSE(m_system.IsOpen());
}

TEST_F(CCameraHubSystemTest, shouldOpenSystemForFirstConnection)
{
    ASSERT_TRUE(m_pHub->Open("first", SHORT_TIMEOUT, {}));

    EXPECT_EQ(m_iOpenings, 1);
}

TEST_F(CCameraHubSystemTest, shouldTryAgainToOpenSystemAfterFailure)
{
    m_system.SetOnOpen([this] {
        if (++m_iOpenings == 1)
        {
            throw RUNTIME_EXCEPTION("the SDK is not installed");
        }
    });
    ASSERT_FALSE(m_pHub->Find(LONG_TIMEOUT, {}));

    EXPECT_TRUE(m_pHub->Find(LONG_TIMEOUT, {}));
}

/**
 * @brief Fixture that connects to a camera in another thread and tells when that thread has reached a certain point.
 */
class CCameraHubThreadTest : public CCameraHubLaterFindTest
{
protected:
    /**
     * @brief Connect to the camera of the table in another thread.
     * @param timeout Time for the connection
     * @return What the connecting returned, once it has ended
     */
    std::future<OpenedConnection> OpenInThread(std::chrono::milliseconds timeout)
    {
        return std::async(std::launch::async, [this, timeout] { return m_hub.Open(m_known.sSerialNumber, timeout, m_openStop.get_token()); });
    }

    /**
     * @brief Expect that a search ends although another thread is still connecting to a camera.
     * @param connection What the connecting will return
     */
    void ExpectSearchDuring(const std::future<OpenedConnection>& connection)
    {
        std::future<std::expected<HubSurvey, CameraFailure>> survey = std::async(std::launch::async, [this] { return Find(); });
        EXPECT_EQ(survey.wait_for(NO_WAIT), std::future_status::ready);
        EXPECT_EQ(connection.wait_for(std::chrono::seconds{0}), std::future_status::timeout);
        // A search that waits for the connecting ends with it.
        if (HasFailure())
        {
            m_openStop.request_stop();
        }
        EXPECT_TRUE(survey.get());
    }

    std::stop_source m_openStop;
    std::once_flag m_reachedOnce;
    std::latch m_reached{1};
};

TEST_F(CCameraHubThreadTest, shouldSearchWhileAnotherThreadWaitsForCameraToAppear)
{
    m_camera.SetPluggedIn(false);
    m_camera.SetOnSearch([this] { std::call_once(m_reachedOnce, [this] { m_reached.count_down(); }); });
    std::future<OpenedConnection> connection = OpenInThread(LONG_TIMEOUT);
    m_reached.wait();

    ExpectSearchDuring(connection);

    m_camera.SetPluggedIn(true);
    EXPECT_TRUE(connection.get());
}

TEST_F(CCameraHubThreadTest, shouldSearchWhileAnotherThreadWaitsForCameraToTakeItsAddress)
{
    m_camera.SetOnWrite(GEV_DEVICE_FORCE_IP, [this] {
        m_camera.SetPluggedIn(false);
        m_reached.count_down();
    });
    std::future<OpenedConnection> connection = OpenInThread(LONG_TIMEOUT);
    m_reached.wait();

    ExpectSearchDuring(connection);

    m_camera.SetPluggedIn(true);
    EXPECT_TRUE(connection.get());
    EXPECT_EQ(m_camera.GetSetting(CAMERA_IP_ADDRESS), m_known.sAddress);
}

TEST_F(CCameraHubThreadTest, shouldGiveUpWhenNetworkInterfaceDisappears)
{
    // Not longer than the pause before the first attempt, so there is only one.
    constexpr std::chrono::seconds TIMEOUT{1};
    m_camera.SetOnWrite(GEV_DEVICE_FORCE_IP, [this] {
        m_system.RemoveInterface(m_camera);
        // On a busy computer, the attempt may come before the search below, while the system still lists the interface.
        m_camera.SetPluggedIn(false);
        m_reached.count_down();
    });
    std::future<OpenedConnection> connection = OpenInThread(TIMEOUT);
    m_reached.wait();

    EXPECT_THAT(Find().value().cameras, SizeIs(1));

    const OpenedConnection opened = connection.get();
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().kind, CameraFailureKind::TimedOut);
    EXPECT_FALSE(m_camera.IsConnected());
}

TEST_F(CCameraHubThreadTest, shouldUseOneCameraWhileAnotherIsBeingConnected)
{
    OpenedConnection distantConnection = m_hub.Open("distant", SHORT_TIMEOUT, {});
    ASSERT_TRUE(distantConnection);
    std::latch released{1};
    m_camera.SetOnSearch([this, &released] {
        std::call_once(m_reachedOnce, [this] { m_reached.count_down(); });
        released.wait();
    });
    std::future<OpenedConnection> connection = OpenInThread(LONG_TIMEOUT);
    m_reached.wait();

    std::future<void> use = std::async(std::launch::async, [&distantConnection] {
        EXPECT_TRUE((*distantConnection)->WriteValue(CameraValueId::ExposureMs, 10));
        EXPECT_EQ((*distantConnection)->ReadValue(CameraValueId::ExposureMs).value().value, 10);
        EXPECT_TRUE((*distantConnection)->Start(CaptureMode::Continuous, [](const GrabbedFrame&) {}));
        distantConnection->reset();
    });

    EXPECT_EQ(use.wait_for(NO_WAIT), std::future_status::ready);
    released.count_down();
    use.get();
    EXPECT_FALSE(m_distantCamera.IsConnected());
    EXPECT_TRUE(connection.get());
}

// `CPortCall` fails the test when both threads are in a function of the SDK at the same time.
TEST_F(CCameraHubThreadTest, shouldLetOnlyOneThreadUseNetworks)
{
    constexpr int ROUNDS = 20;
    for (CFakeCamera& camera : {std::ref(m_camera), std::ref(m_distantCamera)})
    {
        camera.SetOnSearch([] { std::this_thread::sleep_for(std::chrono::milliseconds{1}); });
    }
    std::future<void> connecting = std::async(std::launch::async, [this] {
        for (int i = 0; i < ROUNDS; ++i)
        {
            EXPECT_TRUE(m_hub.Open(m_known.sSerialNumber, std::chrono::milliseconds{0}, {}));
        }
    });

    for (int i = 0; i < ROUNDS; ++i)
    {
        EXPECT_THAT(Find().value().cameras, SizeIs(3));
    }

    connecting.get();
    EXPECT_EQ(m_camera.GetConnectionCount(), ROUNDS);
}
