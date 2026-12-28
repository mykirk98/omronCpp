#include "CameraFinder.h"

#include <array>
#include <chrono>
#include <expected>
#include <functional>
#include <map>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraFailure.h"
#include "CameraInfo.h"
#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "config.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Key;
using testing::SizeIs;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static constexpr std::chrono::seconds LONG_TIMEOUT{30};
static constexpr std::chrono::milliseconds SHORT_TIMEOUT{50};

/**
 * @brief Fixture with two cameras on one network and a third one on another. `CAMERA_MAP` lists only the first.
 */
class CCameraFinderTest : public testing::Test
{
protected:
    CCameraFinderTest()
    {
        m_camera.AddNeighbor(m_neighbor);
    }

    /**
     * @brief Find the cameras.
     * @param timeout Time for the search
     * @return What the search returned
     */
    std::expected<std::vector<CameraInfo>, CameraFailure> Find(std::chrono::milliseconds timeout = LONG_TIMEOUT) const
    {
        return gige::FindCameras(timeout, m_stopSource.get_token(), m_log.GetLogger());
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_neighbor{"neighbor", m_known.sHostAddress};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeCamera m_distantCamera{"distant", m_known.sHostAddress};
    CFakeSystem m_system{m_camera, m_distantCamera};
    std::stop_source m_stopSource;
};

TEST_F(CCameraFinderTest, shouldFindEveryCameraOfEveryNetwork)
{
    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_TRUE(cameras);
    EXPECT_THAT(*cameras, UnorderedElementsAre(FieldsAre(m_known.sSerialNumber, "Fake model", m_known.sName),
                                               FieldsAre("neighbor", "Fake model", ""),
                                               FieldsAre("distant", "Fake model", "")));
}

TEST_F(CCameraFinderTest, shouldReturnEmptyListWhenThereIsNoCamera)
{
    m_camera.SetPluggedIn(false);
    m_distantCamera.SetPluggedIn(false);

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_TRUE(cameras);
    EXPECT_THAT(*cameras, IsEmpty());
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_F(CCameraFinderTest, shouldFindCameraThatIsPluggedInLater)
{
    m_distantCamera.SetPluggedIn(false);
    ASSERT_THAT(Find().value(), SizeIs(2));

    m_distantCamera.SetPluggedIn(true);

    EXPECT_THAT(Find().value(), SizeIs(3));
}

TEST_F(CCameraFinderTest, shouldNotTouchAnyCamera)
{
    const std::vector<std::map<std::string, std::string>> settingsBefore = {m_camera.GetSettings(), m_neighbor.GetSettings(), m_distantCamera.GetSettings()};
    ASSERT_THAT(settingsBefore, Each(Contains(Key(GEV_DEVICE_IP_ADDRESS))));

    ASSERT_TRUE(Find());

    EXPECT_THAT(settingsBefore, ElementsAre(m_camera.GetSettings(), m_neighbor.GetSettings(), m_distantCamera.GetSettings()));
    EXPECT_EQ(m_camera.GetConnectionCount(), 0);
    EXPECT_EQ(m_neighbor.GetConnectionCount(), 0);
    EXPECT_EQ(m_distantCamera.GetConnectionCount(), 0);
}

TEST_F(CCameraFinderTest, shouldLogEachFoundCameraAsInfo)
{
    ASSERT_TRUE(Find());

    const std::vector<std::string> lines = m_log.GetLines();
    EXPECT_THAT(lines, SizeIs(3));
    EXPECT_THAT(lines, Each(AllOf(StartsWith("[info] "), HasSubstr("Fake model"))));
    EXPECT_THAT(lines, Contains(AllOf(HasSubstr(m_known.sSerialNumber), HasSubstr(m_known.sName))));
    EXPECT_THAT(lines, Contains(HasSubstr("neighbor")));
    EXPECT_THAT(lines, Contains(HasSubstr("distant")));
}

TEST_F(CCameraFinderTest, shouldNotUseSdkWhenAlreadyStopped)
{
    int iOpenings = 0;
    m_system.SetOnOpen([&iOpenings] { ++iOpenings; });
    m_stopSource.request_stop();

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(iOpenings, 0);
}

TEST_F(CCameraFinderTest, shouldNotSearchWhenNoTimeIsLeft)
{
    int iOpenings = 0;
    m_system.SetOnOpen([&iOpenings] { ++iOpenings; });

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find(std::chrono::milliseconds{0});

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(cameras.error().sCause, HasSubstr("starting the SDK"));
    EXPECT_EQ(iOpenings, 0);
}

/**
 * @brief Fixture that counts the calls of the SDK that search the network or read a camera. Its parameter is the number of the call in which something happens.
 */
class CCameraFinderCallTest : public CCameraFinderTest, public testing::WithParamInterface<int>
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

TEST_P(CCameraFinderCallTest, shouldEndWithCallUnderWayWhenStopped)
{
    SetEvent([this] { m_stopSource.request_stop(); });

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::Stopped);
    EXPECT_EQ(m_iCalls, GetParam());
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraFinderCallTest, shouldEndWithCallUnderWayWhenTimeIsOver)
{
    // What the search is doing after each number of calls.
    constexpr std::array<const char*, 5> ACTIVITIES{"starting the SDK", "searching the networks", "reading a camera", "reading a camera", "reading a camera"};
    SetEvent([] { std::this_thread::sleep_for(2 * SHORT_TIMEOUT); });

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find(SHORT_TIMEOUT);

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::TimedOut);
    // On a busy computer, the time may be over before the call that waits.
    EXPECT_LE(m_iCalls, GetParam());
    EXPECT_THAT(cameras.error().sCause, HasSubstr(ACTIVITIES.at(m_iCalls)));
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraFinderCallTest, shouldReportFailureOfSdkOnlyToCaller)
{
    SetEvent([] { throw RUNTIME_EXCEPTION("the network is down"); });

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(cameras.error().sCause, HasSubstr("the network is down"));
    EXPECT_THAT(m_log.GetLines(), IsEmpty());
}

TEST_P(CCameraFinderCallTest, shouldReportStopWhenStoppedCallFails)
{
    SetEvent([this] {
        m_stopSource.request_stop();
        throw RUNTIME_EXCEPTION("the network is down");
    });

    const std::expected<std::vector<CameraInfo>, CameraFailure> cameras = Find();

    ASSERT_FALSE(cameras);
    EXPECT_EQ(cameras.error().kind, CameraFailureKind::Stopped);
}

// The first call searches the network, and each of the others reads one camera.
INSTANTIATE_TEST_SUITE_P(EachCall, CCameraFinderCallTest, testing::Range(1, 5));
