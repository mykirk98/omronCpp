#include "CameraConnection.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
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
#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "config.h"

using testing::Contains;
using testing::Each;
using testing::HasSubstr;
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
    OpenedConnection Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout = SHORT_TIMEOUT) const
    {
        return CCameraConnection::Open(sSerialNumber, timeout, m_stopSource.get_token(), m_log.GetLogger());
    }

    /**
     * @brief Expect that the camera of the table does not get connected, and that only the caller learns why.
     * @param kind What the caller learns
     * @param sCause Part of the cause that the caller learns
     * @param timeout Time for the connection
     */
    void ExpectFailure(CameraFailureKind kind, const std::string& sCause, std::chrono::milliseconds timeout = SHORT_TIMEOUT) const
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
        EXPECT_EQ(camera.IsReceiving(), bNamed);
        EXPECT_EQ(camera.GetConnectionCount(), bNamed ? 1 : 0);
        EXPECT_EQ(camera.GetCameraSettings() == settingsBefore.at(i), !bNamed);
    }
}

INSTANTIATE_TEST_SUITE_P(EachCamera, CCameraConnectionChoiceTest, testing::Range(size_t{0}, size_t{3}));

TEST_F(CCameraConnectionTest, shouldMakeCameraWaitForSoftwareTrigger)
{
    const OpenedConnection connection = Open(m_known.sSerialNumber);

    ASSERT_TRUE(connection);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
    EXPECT_EQ(m_camera.GetSetting(TRIGGER_SOURCE), TRIGGER_SOURCE_SOFTWARE);
    EXPECT_FALSE(m_camera.IsExecuted(TRIGGER_SOFTWARE));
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
    const std::string sAddressBefore = camera.GetSetting(CAMERA_IP_ADDRESS);

    const OpenedConnection connection = CCameraConnection::Open(known.sSerialNumber, SHORT_TIMEOUT, {}, log.GetLogger());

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
    EXPECT_TRUE(m_camera.IsReceiving());
    EXPECT_EQ(m_firstCamera.GetConnectionCount(), 0);
}

TEST(CameraConnectionInterfaceTest, shouldConnectWhenNetworkInterfaceAppearsLater)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress};
    CFakeCamera otherCamera{"other", known.sHostAddress};
    CFakeSystem system{otherCamera};
    int iSearches = 0;
    otherCamera.SetOnSearch([&system, &camera, &iSearches] {
        if (++iSearches == 1)
        {
            system.AddInterface(camera);
        }
    });

    const OpenedConnection connection = CCameraConnection::Open(known.sSerialNumber, LONG_TIMEOUT, {}, log.GetLogger());

    ASSERT_TRUE(connection);
    EXPECT_TRUE(camera.IsReceiving());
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

TEST_F(CCameraConnectionTest, shouldDisconnectWhenStoppedWhileTriggerIsSetUp)
{
    m_camera.SetOnWrite(TRIGGER_MODE, [this] { m_stopSource.request_stop(); });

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

TEST_F(CCameraConnectionTest, shouldReportCameraWithoutSoftwareTrigger)
{
    m_camera.LockSetting(TRIGGER_MODE);

    ExpectFailure(CameraFailureKind::Failed, "Cannot set TriggerMode to On");
}

TEST_F(CCameraConnectionTest, shouldReportCameraThatCannotStart)
{
    m_camera.RefuseToStart("the camera is asleep");

    ExpectFailure(CameraFailureKind::Failed, "the camera is asleep");
}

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
     * @brief Expect that the next image is there already and holds a certain frame.
     * @param frameID Number of the frame
     */
    void ExpectFrame(uint8_t frameID) const
    {
        const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(std::chrono::milliseconds{0});
        ASSERT_TRUE(image);
        EXPECT_THAT(GetValues(*image), Each(frameID));
    }

    std::unique_ptr<CCameraConnection> m_pConnection;
};

TEST_F(CConnectedCameraTest, shouldDropImagesFromBeforeRequest)
{
    m_camera.SetOnWrite(TRIGGER_SOFTWARE, [this] { m_camera.DeliverImage(3, StApi::StPFNC_Mono8); });
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);

    ASSERT_TRUE(m_pConnection->Trigger());

    ExpectFrame(3);
    EXPECT_FALSE(m_pConnection->WaitForImage(std::chrono::milliseconds{0}));
}

TEST_F(CConnectedCameraTest, shouldReceiveOneImageAfterAnother)
{
    uint8_t frameID = 0;
    m_camera.SetOnWrite(TRIGGER_SOFTWARE, [this, &frameID] { m_camera.DeliverImage(++frameID, StApi::StPFNC_Mono8); });

    for (const uint8_t expectedID : {1, 2, 3})
    {
        ASSERT_TRUE(m_pConnection->Trigger());
        ExpectFrame(expectedID);
    }
}

TEST_F(CConnectedCameraTest, shouldDropIncompleteImage)
{
    ASSERT_TRUE(m_pConnection->Trigger());

    m_camera.DeliverIncompleteImage(1);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);

    ExpectFrame(2);
    EXPECT_THAT(m_log.GetLines(), Contains("[warning] [" + m_known.sName + "] Frame 1 is incomplete and was dropped.").Times(1));
}

TEST_F(CConnectedCameraTest, shouldWaitUntilImageComes)
{
    ASSERT_TRUE(m_pConnection->Trigger());
    const std::jthread sdkThread{[this] {
        std::this_thread::sleep_for(SHORT_TIMEOUT);
        m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    }};

    EXPECT_TRUE(m_pConnection->WaitForImage(LONG_TIMEOUT));
}

TEST_F(CConnectedCameraTest, shouldGiveUpWhenNoImageComes)
{
    ASSERT_TRUE(m_pConnection->Trigger());

    const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(SHORT_TIMEOUT);

    ASSERT_FALSE(image);
    EXPECT_EQ(image.error().kind, CameraFailureKind::TimedOut);
    EXPECT_THAT(image.error().sCause, HasSubstr("50"));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CConnectedCameraTest, shouldReportFailedRequest)
{
    m_camera.LockSetting(TRIGGER_SOFTWARE);

    const std::expected<void, CameraFailure> requested = m_pConnection->Trigger();

    ASSERT_FALSE(requested);
    EXPECT_EQ(requested.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(requested.error().sCause, HasSubstr("not writable"));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CConnectedCameraTest, shouldKeepPositionOfEachPixel)
{
    std::vector<uint8_t> pixels(IMAGE_WIDTH * IMAGE_HEIGHT);
    std::iota(pixels.begin(), pixels.end(), uint8_t{0});
    m_camera.DeliverPixels(pixels, StApi::StPFNC_Mono8);

    const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(image);
    ASSERT_EQ(image->size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_EQ(image->at<uint8_t>(0, 1), 1);
    EXPECT_EQ(image->at<uint8_t>(1, 0), IMAGE_WIDTH);
    EXPECT_EQ(image->at<uint8_t>(IMAGE_HEIGHT - 1, IMAGE_WIDTH - 1), IMAGE_WIDTH * IMAGE_HEIGHT - 1);
}

TEST_F(CConnectedCameraTest, shouldShowRedSceneAsRed)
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

    const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(image);
    ASSERT_EQ(image->type(), CV_8UC3);
    ASSERT_EQ(image->size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_THAT(std::vector<cv::Vec3b>(image->reshape(3, 1)), Each(cv::Vec3b(0, 0, 200))); // blue, green, red
}

TEST_F(CConnectedCameraTest, shouldReportImageThatCannotBeConverted)
{
    m_camera.DeliverImage(1, StApi::StPFNC_Mono32);

    const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(LONG_TIMEOUT);

    ASSERT_FALSE(image);
    EXPECT_EQ(image.error().kind, CameraFailureKind::Failed);
    EXPECT_THAT(image.error().sCause, HasSubstr("Mono32"));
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

class CConnectedCameraFormatTest : public CConnectedCameraTest, public testing::WithParamInterface<ReceivedFormat>
{
};

TEST_P(CConnectedCameraFormatTest, shouldConvertToEightBits)
{
    m_camera.DeliverImage(1, GetParam().pixelFormat);

    const std::expected<cv::Mat, CameraFailure> image = m_pConnection->WaitForImage(std::chrono::milliseconds{0});

    ASSERT_TRUE(image);
    EXPECT_EQ(image->type(), GetParam().iType);
    EXPECT_EQ(image->size(), cv::Size(IMAGE_WIDTH, IMAGE_HEIGHT));
    EXPECT_THAT(GetValues(*image), Each(GetParam().iValue));
}

// Two bytes that are 1 make the value 257, of which the highest 8 bits of the format stay.
INSTANTIATE_TEST_SUITE_P(EachFormat, CConnectedCameraFormatTest,
                         testing::Values(ReceivedFormat{"Mono8", StApi::StPFNC_Mono8, CV_8UC1, 1},
                                         ReceivedFormat{"Mono10", StApi::StPFNC_Mono10, CV_8UC1, 257 >> 2},
                                         ReceivedFormat{"Mono12", StApi::StPFNC_Mono12, CV_8UC1, 257 >> 4},
                                         ReceivedFormat{"Mono16", StApi::StPFNC_Mono16, CV_8UC1, 257 >> 8},
                                         ReceivedFormat{"BayerRG8", StApi::StPFNC_BayerRG8, CV_8UC3, 1},
                                         ReceivedFormat{"BayerGB12", StApi::StPFNC_BayerGB12, CV_8UC3, 257 >> 4},
                                         ReceivedFormat{"RGB8", StApi::StPFNC_RGB8, CV_8UC3, 1}));

TEST_F(CConnectedCameraTest, shouldDisconnectWhenDestroyed)
{
    m_pConnection.reset();

    EXPECT_FALSE(m_camera.IsReceiving());
    EXPECT_FALSE(m_camera.IsConnected());
    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CConnectedCameraTest, shouldDisconnectCameraThatDoesNotAnswer)
{
    m_camera.RefuseToStop("the camera is asleep");

    m_pConnection.reset();

    EXPECT_FALSE(m_camera.IsReceiving());
    EXPECT_FALSE(m_camera.IsConnected());
}
