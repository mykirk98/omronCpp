#include "SharedCameraGateway.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "ICameraNetwork.h"
#include "IConnectedCamera.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"
#include "Notice.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::AllOf;
using testing::Contains;
using testing::ElementsAre;
using testing::IsEmpty;
using testing::NiceMock;
using testing::Not;
using testing::Optional;
using testing::ReturnRef;
using testing::SizeIs;
using testing::StartsWith;
using testing::VariantWith;

using Connection = std::expected<std::unique_ptr<IConnectedCamera>, CameraError>;

static constexpr seconds FIND_TIMEOUT{30};
static constexpr seconds CONNECT_TIMEOUT{60}; // Longer than the program waits, so that another thread always comes in time.
static constexpr milliseconds A_MOMENT{20};   // In which another thread gets as far as it can.
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused"};

/** @brief Tell why there is no connection, or nothing when there is one. */
static std::optional<CameraErrorKind> GetErrorKind(const Connection& connection)
{
    return connection ? std::nullopt : std::optional{connection.error().kind};
}

/** @brief A network whose search is over just before a stop is requested. */
class CLateStopNetwork final : public ICameraNetwork
{
public:
    /**
     * @param stopSource Gets the stop at the end of every search; must outlive this object.
     */
    explicit CLateStopNetwork(std::stop_source& stopSource)
        : m_stopSource{stopSource}
    {
    }

    [[nodiscard]] std::expected<NetworkSurvey, CameraError> Find(milliseconds /*timeout*/, std::stop_token /*stopToken*/) override
    {
        m_stopSource.request_stop();
        return NetworkSurvey{};
    }

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& /*camera*/, milliseconds /*timeout*/, std::stop_token /*stopToken*/) override
    {
        return std::unexpected{REFUSED};
    }

    [[nodiscard]] std::expected<void, CameraError> SendSignals(std::span<const std::string> /*portIds*/, const SignalHandler& /*onSending*/) override
    {
        return std::unexpected{REFUSED};
    }

private:
    std::stop_source& m_stopSource;
};

/** @brief A connected camera whose functions work and do nothing, until a test lets one throw. */
class CMockLiveCamera : public ILiveCamera
{
public:
    MOCK_METHOD(const CameraFormat&, GetFormat, (), (const, noexcept, override));
    MOCK_METHOD((std::expected<SettingValue, CameraError>), Read, (CameraSetting setting), (override));
    MOCK_METHOD((std::expected<void, CameraError>), Write, (CameraSetting setting, double value), (override));
    MOCK_METHOD((std::expected<void, CameraError>), StartWhiteBalance, (), (override));
    MOCK_METHOD((std::expected<bool, CameraError>), IsWhiteBalanceRunning, (), (override));
    MOCK_METHOD((std::expected<void, CameraError>), StopWhiteBalance, (), (override));
    MOCK_METHOD((std::expected<ShootingSetup, CameraError>), ReadShooting, (), (override));
    MOCK_METHOD((std::expected<void, CameraError>), RestoreShooting, (const ShootingSetup& setup, bool bSignalKeys), (override));
    MOCK_METHOD((std::expected<bool, CameraError>), ReadClockSync, (), (override));
    MOCK_METHOD((std::expected<void, CameraError>), WriteClockSync, (bool bOn), (override));
    MOCK_METHOD((std::expected<std::optional<std::string>, CameraError>), ReadClock, (), (override));
    MOCK_METHOD((std::expected<void, CameraError>), Shoot, (ShootingMode mode, FrameHandler onFrame), (override));
    MOCK_METHOD((std::expected<void, CameraError>), RequestImage, (), (override));
    MOCK_METHOD((std::expected<CameraFrame, CameraError>), WaitForImage, (milliseconds timeout), (override));
    MOCK_METHOD((std::expected<uint64_t, CameraError>), ReadLostFrameCount, (), (override));
};

/** @brief The nine cameras, which both workspaces have in their lists. `SERIAL1` is the grey camera `1MP_1` and `SERIAL3` the color camera `5MP_1`. */
class CSharedCameraGatewayTest : public testing::Test
{
protected:
    /** @brief Search as the program does. */
    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::stop_token stopToken = {})
    {
        return m_gateway.Find(FIND_TIMEOUT, std::move(stopToken));
    }

    /** @brief Connect to a camera for the inspection. */
    [[nodiscard]] Connection Connect(const std::string& sSerialNumber, milliseconds timeout = CONNECT_TIMEOUT, std::stop_token stopToken = {})
    {
        return m_gateway.Connect(m_connected.GetCamera(sSerialNumber).GetCamera(), timeout, std::move(stopToken));
    }

    /** @brief Connect to `SERIAL1` for the inspection in another thread, and expect that it waits. */
    [[nodiscard]] std::future<Connection> StartToConnect(std::stop_token stopToken = {})
    {
        std::promise<void> started;
        std::future<Connection> connection = std::async(std::launch::async, [this, stopToken, &started] {
            started.set_value();
            return Connect("SERIAL1", CONNECT_TIMEOUT, stopToken);
        });
        started.get_future().wait();
        EXPECT_EQ(connection.wait_for(A_MOMENT), std::future_status::timeout);
        return connection;
    }

    /** @brief Let the thread that connects begin with `SERIAL1`, which a person has just checked. */
    void BeginToCheckFirstCamera()
    {
        ASSERT_TRUE(m_roster.Check("SERIAL1"));
        ASSERT_TRUE(m_roster.TakeLinkTask(steady_clock::now()).has_value());
    }

    /** @brief Connect the camera workspace to `SERIAL1`, which then does the same each time that it is told when to capture. */
    void AdmitFirstCamera(const std::function<std::expected<void, CameraError>(ShootingMode mode)>& onShoot)
    {
        auto pLive = std::make_unique<NiceMock<CMockLiveCamera>>();
        ON_CALL(*pLive, GetFormat).WillByDefault(ReturnRef(m_format));
        ON_CALL(*pLive, Shoot).WillByDefault([onShoot](ShootingMode mode, const FrameHandler&) { return onShoot(mode); });
        BeginToCheckFirstCamera();
        std::unique_ptr<CCheckedCamera> pCamera = CCheckedCamera::Create(m_connected.GetCamera("SERIAL1").GetCamera(), std::move(pLive), m_connected.GetCameraObservers(), m_connected.GetLogger()).value();
        ASSERT_EQ(m_roster.Admit(std::move(pCamera), steady_clock::now()), nullptr);
    }

    /** @brief Tell how a camera is doing. */
    [[nodiscard]] CameraStatus GetStatus(const std::string& sSerialNumber) const
    {
        return m_connected.GetRow(sSerialNumber).status;
    }

    /** @brief List the serial numbers of the cameras in the list. */
    [[nodiscard]] std::vector<std::string> GetSerialNumbers() const
    {
        std::vector<std::string> serialNumbers;
        for (const CameraRow& row : m_connected.GetRosterObserver().GetCalls().back().rows)
        {
            serialNumbers.push_back(row.camera.sSerialNumber);
        }

        return serialNumbers;
    }

    /** @brief Do something and tell what a camera was told meanwhile. */
    [[nodiscard]] std::vector<std::string> GetCallsDuring(const std::string& sSerialNumber, const std::function<void()>& act)
    {
        const size_t countBefore = m_connected.GetCamera(sSerialNumber).GetCalls().size();
        act();
        std::vector<std::string> calls = m_connected.GetCamera(sSerialNumber).GetCalls();
        calls.erase(calls.begin(), calls.begin() + static_cast<std::ptrdiff_t>(countBefore));
        return calls;
    }

    /** @brief Expect that the inspection gets an image as the camera sends it, and why there is none. */
    void ExpectImages(const std::string& sSerialNumber)
    {
        const cv::Mat image(2, 3, CV_8UC3, cv::Scalar::all(7));
        m_connected.GetCamera(sSerialNumber).SetAnswer([&image](size_t number) -> std::expected<CameraFrame, CameraError> {
            return number == 1 ? std::expected<CameraFrame, CameraError>{CameraFrame{.image = image, .receivedAt = steady_clock::now()}} : std::unexpected{REFUSED};
        });
        const Connection connection = Connect(sSerialNumber);
        ASSERT_TRUE(connection.has_value());

        ASSERT_TRUE((*connection)->RequestImage().has_value());
        const std::expected<cv::Mat, CameraError> received = (*connection)->WaitForImage(seconds{5});
        ASSERT_TRUE(received.has_value());
        EXPECT_EQ(received->data, image.data);

        ASSERT_TRUE((*connection)->RequestImage().has_value());
        const std::expected<cv::Mat, CameraError> refused = (*connection)->WaitForImage(seconds{5});
        ASSERT_FALSE(refused.has_value());
        EXPECT_EQ(refused.error().sCause, REFUSED.sCause);

        m_connected.GetCamera(sSerialNumber).SetTaskResult(CameraTask::RequestImage, std::unexpected{REFUSED});
        EXPECT_FALSE((*connection)->RequestImage().has_value());
    }

    const CameraFormat m_format{.iWidth = 8, .iHeight = 8, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 64};
    CConnectedRoster m_connected;
    CCameraRoster& m_roster = m_connected.GetRoster();
    CFakeLogger m_logger; // Without the lines of the cameras.
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_logger};
    CSharedCameraGateway m_gateway{m_connected.GetNetwork(), m_roster, m_notices, m_logger};
};

TEST_F(CSharedCameraGatewayTest, shouldPutTheFoundCamerasIntoTheListWithoutConnecting)
{
    m_roster.ReplaceFound({});
    m_connected.GetCamera("SERIAL2").SetInUse(true);

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find();

    // The inspection gets a camera that another program uses too, because connecting to it tells what is wrong.
    ASSERT_TRUE(found.has_value());
    EXPECT_THAT(*found, AllOf(SizeIs(9), Contains(m_connected.GetCamera("SERIAL2").GetCamera())));
    EXPECT_THAT(GetSerialNumbers(), SizeIs(9));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::InUse);
    EXPECT_THAT(m_connected.GetNetwork().GetCalls(), ElementsAre("Find 30000ms"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldKeepOnlyCheckedAndInspectedCamerasAfterASearchThatFailed)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    const Connection inspected = Connect("SERIAL3");
    m_connected.GetNetwork().SetFindResult(std::unexpected{REFUSED});
    const size_t loggedBefore = m_logger.GetLines().size();

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find();

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error().sCause, REFUSED.sCause);
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL1", "SERIAL3"));
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraNotFound>(testing::_)));
    // Whoever asked for the search logs that.
    EXPECT_THAT(m_logger.GetLines(), SizeIs(loggedBefore));
}

TEST_F(CSharedCameraGatewayTest, shouldTellThatNoCameraIsFoundWhenTheSearchTakesTooLong)
{
    m_connected.GetNetwork().SetFindTime(FIND_TIMEOUT + milliseconds{1});

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find();

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error().kind, CameraErrorKind::TimedOut);
    EXPECT_THAT(GetSerialNumbers(), IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraNotFound>(testing::_)));
}

TEST_F(CSharedCameraGatewayTest, shouldTellThatNoCameraIsFoundWhenTheListIsEmpty)
{
    m_connected.GetNetwork().SetFindResult(NetworkSurvey{});

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find();

    ASSERT_TRUE(found.has_value());
    EXPECT_THAT(*found, IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraNotFound>(testing::_)));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldNotTellThatNoCameraIsFoundWhileACheckedOneIsLeft)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    m_notices.ShowLogged(CameraNotFound{});
    m_connected.GetNetwork().SetFindResult(NetworkSurvey{});

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find();

    ASSERT_TRUE(found.has_value());
    EXPECT_THAT(*found, IsEmpty());
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL1"));
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CSharedCameraGatewayTest, shouldLeaveTheListAndTheNoticeAfterAStop)
{
    m_notices.ShowLogged(CameraNotFound{});
    std::stop_source stopSource;
    m_connected.GetNetwork().SetOnFind([&stopSource](const std::stop_token& stopToken) {
        stopSource.request_stop();
        // Otherwise the search goes on until its time is over.
        EXPECT_TRUE(stopToken.stop_requested());
    });

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = Find(stopSource.get_token());

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error().kind, CameraErrorKind::Stopped);
    EXPECT_THAT(GetSerialNumbers(), SizeIs(9));
    EXPECT_THAT(m_noticeObserver.GetCalls(), SizeIs(1));
}

TEST_F(CSharedCameraGatewayTest, shouldLeaveTheListAndTheNoticeAfterAStopThatCameTooLateForTheSearch)
{
    std::stop_source stopSource;
    CLateStopNetwork network{stopSource};
    CSharedCameraGateway gateway{network, m_roster, m_notices, m_logger};

    const std::expected<std::vector<CameraDescriptor>, CameraError> found = gateway.Find(FIND_TIMEOUT, stopSource.get_token());

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error().kind, CameraErrorKind::Stopped);
    EXPECT_THAT(GetSerialNumbers(), SizeIs(9));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldTakeOverAConnectedCamera)
{
    m_connected.Connect("SERIAL3", steady_clock::now());
    Connection connection;

    const std::vector<std::string> calls = GetCallsDuring("SERIAL3", [&] { connection = Connect("SERIAL3"); });

    ASSERT_TRUE(connection.has_value());
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Inspecting);
    EXPECT_TRUE(m_connected.GetRow("SERIAL3").bChecked);
    EXPECT_THAT(calls, AllOf(Contains("Shoot OnRequest"), Not(Contains(StartsWith("Open"))), Not(Contains(StartsWith("Write")))));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=5MP_1"));
}

TEST_F(CSharedCameraGatewayTest, shouldGiveTheImagesOfACameraThatItTookOver)
{
    m_connected.Connect("SERIAL3", steady_clock::now());

    ExpectImages("SERIAL3");
}

TEST_F(CSharedCameraGatewayTest, shouldEndTheWhiteBalanceBeforeItTakesOverACamera)
{
    m_connected.Connect("SERIAL3", steady_clock::now());
    m_connected.GetCamera("SERIAL3").SetBalanceEnds(false);
    ASSERT_TRUE(m_roster.Use("SERIAL3", [](CCheckedCamera& camera) { EXPECT_TRUE(camera.StartBalance(steady_clock::now()).has_value()); }));
    Connection connection;

    const std::vector<std::string> calls = GetCallsDuring("SERIAL3", [&] { connection = Connect("SERIAL3"); });

    ASSERT_TRUE(connection.has_value());
    EXPECT_THAT(calls, testing::IsSupersetOf({"StopWhiteBalance", "Shoot OnRequest"}));
    EXPECT_EQ(calls.front(), "StopWhiteBalance");
    EXPECT_FALSE(m_connected.GetSettingsObserver().GetCalls().back().bBalancing);
}

TEST_F(CSharedCameraGatewayTest, shouldReturnACameraThatItTookOver)
{
    m_connected.Connect("SERIAL3", steady_clock::now());
    Connection connection = Connect("SERIAL3");
    ASSERT_TRUE(connection.has_value());
    const steady_clock::time_point before = steady_clock::now();

    const std::vector<std::string> calls = GetCallsDuring("SERIAL3", [&connection] { connection->reset(); });

    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_THAT(calls, AllOf(Contains("Shoot Continuous"), Not(Contains("Disconnect")), Not(Contains(StartsWith("Write")))));
    EXPECT_TRUE(m_connected.GetCamera("SERIAL3").SendFrame({.image = cv::Mat(2, 2, CV_8UC3)}));
    EXPECT_TRUE(m_roster.UseEachConnected([before](CCheckedCamera&, int, steady_clock::time_point connectedAt) { EXPECT_GE(connectedAt, before); }));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=5MP_1", "[info] camera_returned camera=5MP_1"));
}

TEST_F(CSharedCameraGatewayTest, shouldReturnACameraThatDoesNotCaptureOnRequest)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    m_connected.GetCamera("SERIAL1").SetTaskResult(CameraTask::Shoot, std::unexpected{REFUSED});

    const Connection connection = Connect("SERIAL1");

    ASSERT_FALSE(connection.has_value());
    EXPECT_EQ(connection.error().sCause, REFUSED.sCause);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_TRUE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=1MP_1", "[info] camera_returned camera=1MP_1 cause=refused"));
}

TEST_F(CSharedCameraGatewayTest, shouldReturnACameraThatStoppedAnswering)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    Connection connection = Connect("SERIAL1");
    ASSERT_TRUE(connection.has_value());
    m_connected.GetCamera("SERIAL1").SetResponding(false);

    connection->reset();

    // Whoever looks after the images finds out that none come.
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera&) {}));
}

TEST_F(CSharedCameraGatewayTest, shouldReturnACameraWhoseFunctionsThrow)
{
    AdmitFirstCamera([](ShootingMode) -> std::expected<void, CameraError> { throw std::runtime_error{"thrown"}; });

    // Throws once to capture on request and once more on the way back.
    EXPECT_THROW(static_cast<void>(Connect("SERIAL1")), std::runtime_error);

    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera&) {}));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=1MP_1", "[info] camera_returned camera=1MP_1 cause=thrown"));
}

TEST_F(CSharedCameraGatewayTest, shouldReturnACameraOnlyAfterItWasToldToCaptureOnItsOwnAgain)
{
    std::vector<CameraStatus> statuses;
    AdmitFirstCamera([this, &statuses](ShootingMode mode) {
        if (mode == ShootingMode::Continuous)
        {
            statuses.push_back(GetStatus("SERIAL1"));
        }

        return std::expected<void, CameraError>{};
    });
    Connection connection = Connect("SERIAL1");
    ASSERT_TRUE(connection.has_value());

    connection->reset();

    // Another thread may use the camera as soon as it is connected again.
    EXPECT_THAT(statuses, ElementsAre(CameraStatus::Inspecting));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
}

TEST_F(CSharedCameraGatewayTest, shouldTakeOverACameraOnceItIsConnected)
{
    BeginToCheckFirstCamera();
    std::future<Connection> waiting = StartToConnect();

    ASSERT_EQ(m_roster.Admit(m_connected.Open("SERIAL1"), steady_clock::now()), nullptr);

    const Connection connection = waiting.get();
    EXPECT_TRUE(connection.has_value());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_TRUE(m_connected.GetRow("SERIAL1").bChecked);
}

TEST_F(CSharedCameraGatewayTest, shouldTakeOverACameraOnceTheSetThatItCapturesHasEnded)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    std::future<Connection> waiting = StartToConnect();

    EXPECT_THAT(m_connected.GetCamera("SERIAL1").GetCalls(), Not(Contains("Shoot OnRequest")));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    m_roster.EndSet(steady_clock::now());

    const Connection connection = waiting.get();
    EXPECT_TRUE(connection.has_value());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_THAT(m_connected.GetCamera("SERIAL1").GetCalls(), Contains("Shoot OnRequest"));
}

TEST_F(CSharedCameraGatewayTest, shouldNotWaitForTheEndOfASetLongerThanTheTimeout)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    EXPECT_EQ(GetErrorKind(Connect("SERIAL1", A_MOMENT)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldConnectInTheTimeThatIsLeftWhenTheCameraWorkspaceCouldNot)
{
    constexpr milliseconds WAIT{200};
    BeginToCheckFirstCamera();
    std::future<Connection> waiting = StartToConnect();
    std::this_thread::sleep_for(WAIT);
    // Half of it, in case that the other thread was late to begin.
    m_connected.GetCamera("SERIAL1").SetOpenTime(CONNECT_TIMEOUT - WAIT / 2);

    m_roster.Refuse("SERIAL1");

    EXPECT_EQ(GetErrorKind(waiting.get()), CameraErrorKind::TimedOut);
    EXPECT_THAT(m_connected.GetCamera("SERIAL1").GetCalls(), ElementsAre(StartsWith("Open ")));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
}

TEST_F(CSharedCameraGatewayTest, shouldNotWaitForACameraLongerThanTheTimeout)
{
    BeginToCheckFirstCamera();

    EXPECT_EQ(GetErrorKind(Connect("SERIAL1", A_MOMENT)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_THAT(m_connected.GetNetwork().GetCalls(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldNotWaitForACameraAfterAStop)
{
    BeginToCheckFirstCamera();
    std::stop_source stopSource;
    std::future<Connection> waiting = StartToConnect(stopSource.get_token());

    stopSource.request_stop();

    EXPECT_EQ(GetErrorKind(waiting.get()), CameraErrorKind::Stopped);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_THAT(m_connected.GetNetwork().GetCalls(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldNeitherWaitForALostCameraNorConnectToIt)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    m_roster.MarkLost("SERIAL1", steady_clock::now());
    const steady_clock::time_point begin = steady_clock::now();
    Connection connection;

    const std::vector<std::string> calls = GetCallsDuring("SERIAL1", [&] { connection = Connect("SERIAL1"); });

    EXPECT_EQ(GetErrorKind(connection), CameraErrorKind::Failed);
    EXPECT_LT(steady_clock::now() - begin, CONNECT_TIMEOUT / 2);
    EXPECT_THAT(calls, IsEmpty());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldConnectToACameraThatIsNotChecked)
{
    const Connection connection = Connect("SERIAL3");

    ASSERT_TRUE(connection.has_value());
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Inspecting);
    EXPECT_FALSE(m_connected.GetRow("SERIAL3").bChecked);
    EXPECT_THAT(m_connected.GetCamera("SERIAL3").GetCalls(), ElementsAre(StartsWith("Open "), "Shoot OnRequest"));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=5MP_1"));
}

TEST_F(CSharedCameraGatewayTest, shouldGiveTheImagesOfACameraThatItConnectedTo)
{
    ExpectImages("SERIAL3");
}

TEST_F(CSharedCameraGatewayTest, shouldDisconnectACameraThatItConnectedToBeforeTheListTells)
{
    Connection connection = Connect("SERIAL3");
    ASSERT_TRUE(connection.has_value());
    m_connected.GetCamera("SERIAL3").SetOnDisconnect([this] { EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Inspecting); });

    const std::vector<std::string> calls = GetCallsDuring("SERIAL3", [&connection] { connection->reset(); });

    // The camera keeps capturing on request until it has been without power.
    EXPECT_THAT(calls, ElementsAre("Disconnect"));
    EXPECT_FALSE(m_connected.GetCamera("SERIAL3").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Found);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_handed_over camera=5MP_1", "[info] camera_returned camera=5MP_1"));
}

TEST_F(CSharedCameraGatewayTest, shouldLeaveTheListWhenItCannotConnect)
{
    m_connected.GetCamera("SERIAL1").SetOpenResult(std::unexpected{REFUSED});

    const Connection connection = Connect("SERIAL1");

    ASSERT_FALSE(connection.has_value());
    EXPECT_EQ(connection.error().sCause, REFUSED.sCause);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSharedCameraGatewayTest, shouldLeaveTheListAfterAStopWhileItConnects)
{
    std::stop_source stopSource;
    m_connected.GetCamera("SERIAL1").SetOnOpen([&stopSource](const std::stop_token&) { stopSource.request_stop(); });

    EXPECT_EQ(GetErrorKind(Connect("SERIAL1", CONNECT_TIMEOUT, stopSource.get_token())), CameraErrorKind::Stopped);
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
}

TEST_F(CSharedCameraGatewayTest, shouldDisconnectACameraThatDoesNotCaptureOnRequest)
{
    m_connected.GetCamera("SERIAL1").SetTaskResult(CameraTask::Shoot, std::unexpected{REFUSED});

    const Connection connection = Connect("SERIAL1");

    ASSERT_FALSE(connection.has_value());
    EXPECT_EQ(connection.error().sCause, REFUSED.sCause);
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
}

TEST_F(CSharedCameraGatewayTest, shouldConnectToACameraOnceTheCameraWorkspaceHasDisconnectedIt)
{
    m_connected.Connect("SERIAL1", steady_clock::now());
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    std::future<Connection> waiting = StartToConnect();

    m_connected.Settle(steady_clock::now());

    const Connection connection = waiting.get();
    EXPECT_TRUE(connection.has_value());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_FALSE(m_connected.GetRow("SERIAL1").bChecked);
}
