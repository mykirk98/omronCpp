#include "CameraLink.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeLiveCamera.h"
#include "ILogger.h"
#include "Notice.h"
#include "SyncSet.h"
#include "WaitUntil.h"

using std::chrono::milliseconds;
using std::chrono::steady_clock;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Not;
using testing::SizeIs;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};
static constexpr milliseconds A_MOMENT{20};
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused by the test"};
static const CameraError SILENT{.kind = CameraErrorKind::TimedOut, .sCause = "no answer in the test"};
static const ShootingSetup FIRST_SHOOTING{.sMode = "On", .sSignalSource = "Line0", .signalGroupKey = 3, .signalGroupMask = 4};

/** @brief Log that takes a camera away from everybody else as soon as it tells that the camera came back, and keeps no line. */
class CLosingLogger final : public ILogger
{
public:
    /**
     * @param roster Loses the camera; must outlive this object.
     * @param sSerialNumber Serial number of the camera.
     */
    CLosingLogger(CCameraRoster& roster, std::string sSerialNumber)
        : m_roster{roster},
          m_sSerialNumber{std::move(sSerialNumber)}
    {
    }

    void Log(LogLevel /*level*/, std::string_view message) noexcept override
    {
        if (message.starts_with("camera_reconnected"))
        {
            m_roster.MarkLost(m_sSerialNumber, START);
        }
    }

private:
    CCameraRoster& m_roster;
    const std::string m_sSerialNumber;
};

/** @brief The nine cameras, which were found and none of which is checked at first. `SERIAL1` is a grey one with the name `1MP_1` and 70.78 images per second, `SERIAL3` a color one with the name `5MP_1` and 21.95. */
class CCameraLinkTest : public testing::Test
{
protected:
    /** @brief Do every task that is due. */
    void Settle(steady_clock::time_point now = START)
    {
        while (m_link.SettleNext(now, {}))
        {
        }
    }

    /** @brief Connect to a camera, which has to work. */
    void Connect(const std::string& sSerialNumber)
    {
        m_link.Check(sSerialNumber);
        Settle();
        ASSERT_EQ(GetStatus(sSerialNumber), CameraStatus::Connected);
    }

    /** @brief Connect to a camera and let it lose its connection at `START`, which a person gets to know. */
    void ConnectAndLose(const std::string& sSerialNumber)
    {
        Connect(sSerialNumber);
        m_roster.MarkLost(sSerialNumber, START);
        m_notices.Show(CameraLost{.camera = GetCamera(sSerialNumber).GetCamera()}, "lost by the test");
        Settle();
        ASSERT_EQ(GetStatus(sSerialNumber), CameraStatus::Lost);
    }

    [[nodiscard]] CFakeLiveCamera& GetCamera(const std::string& sSerialNumber)
    {
        return m_connected.GetCamera(sSerialNumber);
    }

    /** @brief Tell how a camera is doing. */
    [[nodiscard]] CameraStatus GetStatus(const std::string& sSerialNumber) const
    {
        return m_connected.GetRow(sSerialNumber).status;
    }

    /** @brief Expect that nobody is connected to a camera and that a person can check it. */
    void ExpectFound(const std::string& sSerialNumber)
    {
        EXPECT_FALSE(GetCamera(sSerialNumber).IsConnected());
        EXPECT_EQ(GetStatus(sSerialNumber), CameraStatus::Found);
        EXPECT_FALSE(m_connected.GetRow(sSerialNumber).bChecked);
    }

    /** @brief Expect that a camera has the values that it had before the program connected to it. */
    void ExpectFirstValues(const std::string& sSerialNumber, double frameRate)
    {
        EXPECT_EQ(GetCamera(sSerialNumber).GetShooting(), FIRST_SHOOTING);
        EXPECT_FALSE(GetCamera(sSerialNumber).IsClockSyncOn());
        EXPECT_EQ(GetCamera(sSerialNumber).GetValue(CameraSetting::FrameRate).value, frameRate);
    }

    /** @brief Tell which notice of a type a person sees, or nothing. */
    template <typename NoticeType>
    [[nodiscard]] std::optional<NoticeType> GetVisible() const
    {
        const std::optional<CameraNotice> notice = m_noticeObserver.GetVisible();
        const auto* const pNotice = notice ? std::get_if<NoticeType>(&*notice) : nullptr;
        return pNotice == nullptr ? std::nullopt : std::optional{*pNotice};
    }

    /** @brief Get the log without the values that changed. */
    [[nodiscard]] std::vector<std::string> GetEvents()
    {
        std::vector<std::string> lines = m_connected.GetLogger().GetLines();
        std::erase_if(lines, [](const std::string& sLine) { return sLine.starts_with("[info] camera_value_changed"); });
        return lines;
    }

    /** @brief Tell from when on the images of a connected camera are expected. */
    [[nodiscard]] std::optional<steady_clock::time_point> GetConnectedAt(const std::string& sSerialNumber)
    {
        std::optional<steady_clock::time_point> result;
        EXPECT_TRUE(m_roster.UseEachConnected([&](CCheckedCamera& camera, int, steady_clock::time_point connectedAt) {
            if (camera.GetCamera().sSerialNumber == sSerialNumber)
            {
                result = connectedAt;
            }
        }));
        return result;
    }

    CConnectedRoster m_connected;
    CCameraRoster& m_roster = m_connected.GetRoster();
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_connected.GetLogger()};
    CCameraLink m_link{m_roster, m_notices, m_connected.GetNetwork(), m_connected.GetCameraObservers(), m_connected.GetLogger()};
};

TEST_F(CCameraLinkTest, shouldConnectToACheckedCameraAndLetItSendImages)
{
    m_link.Check("SERIAL3");
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connecting);
    EXPECT_TRUE(m_link.SettleNext(START, {}));

    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_EQ(m_roster.GetSelected(), "SERIAL3");
    EXPECT_EQ(GetCamera("SERIAL3").GetCalls().front(), "Open 30000ms");
    EXPECT_TRUE(GetCamera("SERIAL3").SendFrame({.receivedAt = START}));
    EXPECT_EQ(m_connected.GetFrameObserver().GetCount("SERIAL3"), 1);
    EXPECT_EQ(GetCamera("SERIAL3").GetValue(CameraSetting::FrameRate).value, 3.0);
    EXPECT_TRUE(GetCamera("SERIAL3").IsClockSyncOn());
    EXPECT_THAT(m_connected.GetLogger().GetLines(), ElementsAre("[info] camera_value_changed camera=5MP_1 name=clock_sync from=false to=true by=program",
                                                                "[info] camera_value_changed camera=5MP_1 name=shooting_mode from=\"On Line0\" to=\"Off Line0\" by=program",
                                                                "[info] camera_value_changed camera=5MP_1 name=frames_per_second from=21.95 to=3 by=program",
                                                                "[info] camera_connected camera=5MP_1"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraLinkTest, shouldKeepALowFrameRate)
{
    GetCamera("SERIAL3").SetValue(CameraSetting::FrameRate, {.value = 2.5, .minimum = 0.06, .maximum = 21.95});

    Connect("SERIAL3");
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), Not(Contains(StartsWith("Write FrameRate"))));
}

TEST_F(CCameraLinkTest, shouldLeaveACameraAloneThatMatchesItsClockAlready)
{
    GetCamera("SERIAL3").SetClockSync(true);

    Connect("SERIAL3");
    m_link.Uncheck("SERIAL3");
    Settle();
    ExpectFound("SERIAL3");
    EXPECT_TRUE(GetCamera("SERIAL3").IsClockSyncOn());
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), Not(Contains(StartsWith("WriteClockSync"))));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Not(Contains(HasSubstr("clock_sync"))));
}

TEST_F(CCameraLinkTest, shouldConnectOneCameraWithEachCallInTheOrderInWhichTheyWereChecked)
{
    m_link.Check("SERIAL3");
    m_link.Check("SERIAL1");

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_THAT(GetCamera("SERIAL1").GetCalls(), IsEmpty());

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_FALSE(m_link.SettleNext(START, {}));
}

TEST_F(CCameraLinkTest, shouldIgnoreACameraThatCannotBeChecked)
{
    m_roster.BeginInspection("SERIAL1");

    m_link.Check("SERIAL1");
    EXPECT_FALSE(m_link.SettleNext(START, {}));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CCameraLinkTest, shouldExpectImagesOnlyFromTheTimeAtWhichTheCameraWasConnected)
{
    // Do the task of a camera that takes a moment to connect, and expect that the moment counts.
    const auto expectMomentAdded = [this](steady_clock::time_point now) {
        const steady_clock::time_point before = steady_clock::now();
        ASSERT_TRUE(m_link.SettleNext(now, {}));
        const steady_clock::duration longest = steady_clock::now() - before;
        const std::optional<steady_clock::time_point> connectedAt = GetConnectedAt("SERIAL1");
        ASSERT_NE(connectedAt, std::nullopt);
        EXPECT_GE(*connectedAt, now + A_MOMENT);
        EXPECT_LE(*connectedAt, now + longest);
    };
    GetCamera("SERIAL1").SetOnOpen([](const std::stop_token&) { std::this_thread::sleep_for(A_MOMENT); });

    m_link.Check("SERIAL1");
    expectMomentAdded(START);
    m_roster.MarkLost("SERIAL1", START);
    Settle();
    expectMomentAdded(START + CCameraRoster::RETRY_INTERVAL);
}

TEST_F(CCameraLinkTest, shouldNotConnectToACameraWhoseImagesItCannotShow)
{
    GetCamera("SERIAL1").SetFormat({.iWidth = 1440, .iHeight = 1080, .kind = PixelKind::Other, .sPixelFormat = "Mono12", .bytesPerFrame = 3'110'400});

    m_link.Check("SERIAL1");
    Settle();
    ExpectFound("SERIAL1");
    EXPECT_THAT(GetCamera("SERIAL1").GetCalls(), ElementsAre("Open 30000ms", "Disconnect"));
    const std::optional<PixelFormatNotSupported> notice = GetVisible<PixelFormatNotSupported>();
    ASSERT_NE(notice, std::nullopt);
    EXPECT_EQ(notice->camera, GetCamera("SERIAL1").GetCamera());
    EXPECT_EQ(notice->sPixelFormat, "Mono12");
    EXPECT_THAT(GetEvents(), ElementsAre(StartsWith("[error] pixel_format_not_supported camera=1MP_1 pixel_format=Mono12 cause=")));
}

TEST_F(CCameraLinkTest, shouldGiveUpACameraThatCannotBeConnectedInTime)
{
    GetCamera("SERIAL1").SetOpenTime(milliseconds{30'001});
    GetCamera("SERIAL2").SetOpenTime(milliseconds{30'000});

    m_link.Check("SERIAL1");
    Settle();
    ExpectFound("SERIAL1");
    const std::optional<CameraNotConnected> notice = GetVisible<CameraNotConnected>();
    ASSERT_NE(notice, std::nullopt);
    EXPECT_EQ(notice->sCameraName, "1MP_1");
    EXPECT_THAT(GetEvents(), ElementsAre("[error] camera_not_connected camera=1MP_1 cause=\"the camera did not answer in time\""));

    Connect("SERIAL2");
}

TEST_F(CCameraLinkTest, shouldNotConnectToACameraWhoseValuesCannotBeRead)
{
    GetCamera("SERIAL1").SetReadResult(CameraSetting::Gain, std::unexpected{REFUSED});

    m_link.Check("SERIAL1");
    Settle();
    ExpectFound("SERIAL1");
    EXPECT_NE(GetVisible<CameraNotConnected>(), std::nullopt);
    EXPECT_THAT(GetEvents(), ElementsAre("[error] camera_not_connected camera=1MP_1 cause=\"refused by the test\""));
}

/** @brief A try to connect to `SERIAL3` that fails or is given up. While the connection ends, nobody else may take the camera for free. */
class CFailingConnectTest : public CCameraLinkTest
{
protected:
    void SetUp() override
    {
        m_link.Check("SERIAL3");
        GetCamera("SERIAL3").SetOnDisconnect([this] { m_statusAtDisconnection = GetStatus("SERIAL3"); });
    }

    void TearDown() override
    {
        // The connection of a test that succeeds ends after this object.
        GetCamera("SERIAL3").SetOnDisconnect({});
    }

    /** @brief Expect that a person got to know that there is no connection. */
    void ExpectNotConnectedTold() const
    {
        const std::optional<CameraNotConnected> notice = GetVisible<CameraNotConnected>();
        ASSERT_NE(notice, std::nullopt);
        EXPECT_EQ(notice->sCameraName, "5MP_1");
    }

    std::optional<CameraStatus> m_statusAtDisconnection;
};

TEST_F(CFailingConnectTest, shouldNotConnectToACameraThatDoesNotShootOnItsOwn)
{
    GetCamera("SERIAL3").SetTaskResult(CameraTask::Shoot, std::unexpected{REFUSED});

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_EQ(m_statusAtDisconnection, CameraStatus::Connecting);
    ExpectNotConnectedTold();
    EXPECT_THAT(GetEvents(), ElementsAre("[error] camera_not_connected camera=5MP_1 cause=\"refused by the test\""));
}

TEST_F(CFailingConnectTest, shouldNotConnectToACameraThatDoesNotMatchItsClock)
{
    GetCamera("SERIAL3").SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_EQ(m_statusAtDisconnection, CameraStatus::Connecting);
    ExpectNotConnectedTold();
    EXPECT_THAT(GetEvents(), ElementsAre("[error] camera_not_connected camera=5MP_1 cause=\"refused by the test\""));
}

TEST_F(CFailingConnectTest, shouldGiveBackTheShootingWhenTheCameraRefusesTheFrameRate)
{
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_EQ(m_statusAtDisconnection, CameraStatus::Connecting);
    ExpectNotConnectedTold();
    EXPECT_THAT(GetEvents(), ElementsAre("[error] camera_not_connected camera=5MP_1 cause=\"refused by the test\""));
}

TEST_F(CFailingConnectTest, shouldLogThatACameraKeepsValuesOfTheProgram)
{
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::FrameRate, std::unexpected{SILENT});
    GetCamera("SERIAL3").SetTaskResult(CameraTask::RestoreShooting, std::unexpected{SILENT});

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectNotConnectedTold();
    EXPECT_THAT(GetEvents(), ElementsAre("[warning] camera_values_not_restored camera=5MP_1",
                                         "[error] camera_not_connected camera=5MP_1 cause=\"no answer in the test\""));
}

TEST_F(CFailingConnectTest, shouldGiveUpWithoutANoticeWhenTheCheckIsRemovedMeanwhile)
{
    GetCamera("SERIAL3").SetOnOpen([this](const std::stop_token& stopToken) {
        m_link.Uncheck("SERIAL3");
        EXPECT_TRUE(stopToken.stop_requested());
        EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connecting);
    });

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), IsEmpty());
}

TEST_F(CFailingConnectTest, shouldNotTouchACameraWhoseCheckWasRemovedTooLateToStopTheTry)
{
    GetCamera("SERIAL3").SetOnOpened([this] { m_link.Uncheck("SERIAL3"); });

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), ElementsAre("Open 30000ms", "Disconnect"));
    EXPECT_EQ(m_statusAtDisconnection, CameraStatus::Connecting);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), IsEmpty());
}

TEST_F(CFailingConnectTest, shouldDisconnectACameraWhoseCheckWasRemovedWhileItGotItsValues)
{
    GetCamera("SERIAL3").SetOnWrite([this](CameraSetting, double) { m_link.Uncheck("SERIAL3"); });

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), ElementsAre("[info] camera_connected camera=5MP_1", "[info] camera_disconnected camera=5MP_1"));
    EXPECT_FALSE(m_link.SettleNext(START, {}));
}

TEST_F(CFailingConnectTest, shouldNotTellAFailureAfterTheCheckWasRemoved)
{
    GetCamera("SERIAL3").SetOnWrite([this](CameraSetting, double) { m_link.Uncheck("SERIAL3"); });
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), IsEmpty());
}

TEST_F(CFailingConnectTest, shouldGiveUpWithoutANoticeWhenTheProgramEnds)
{
    std::stop_source ended;
    GetCamera("SERIAL3").SetOnOpen([&ended](const std::stop_token& stopToken) {
        ended.request_stop();
        EXPECT_TRUE(stopToken.stop_requested());
    });

    static_cast<void>(m_link.SettleNext(START, ended.get_token()));
    ExpectFound("SERIAL3");
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), ElementsAre("Open 30000ms"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), IsEmpty());
}

TEST_F(CFailingConnectTest, shouldNotTouchACameraWhenTheProgramEndsTooLateToStopTheTry)
{
    std::stop_source ended;
    GetCamera("SERIAL3").SetOnOpened([&ended] { ended.request_stop(); });

    static_cast<void>(m_link.SettleNext(START, ended.get_token()));
    ExpectFound("SERIAL3");
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), ElementsAre("Open 30000ms", "Disconnect"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetEvents(), IsEmpty());
}

TEST_F(CFailingConnectTest, shouldLeaveTheRestToTheEndOfTheProgramAfterAStop)
{
    Connect("SERIAL3");
    m_link.Uncheck("SERIAL3");
    m_link.Check("SERIAL1");
    std::stop_source ended;
    ended.request_stop();

    EXPECT_FALSE(m_link.SettleNext(START, ended.get_token()));
    EXPECT_TRUE(GetCamera("SERIAL3").IsConnected());
    EXPECT_THAT(GetCamera("SERIAL1").GetCalls(), IsEmpty());

    m_link.CloseAll();
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    ExpectFound("SERIAL1");
}

TEST_F(CFailingConnectTest, shouldLetACameraBeCheckedAgainAfterAnUnexpectedError)
{
    // Once before there is a connection and once while the camera gets its values.
    GetCamera("SERIAL3").SetOnOpen([](const std::stop_token&) { throw std::runtime_error{"thrown by the test"}; });
    EXPECT_THROW(static_cast<void>(m_link.SettleNext(START, {})), std::runtime_error);
    ExpectFound("SERIAL3");

    GetCamera("SERIAL3").SetOnOpen({});
    GetCamera("SERIAL3").SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"thrown by the test"}; });
    m_link.Check("SERIAL3");
    EXPECT_THROW(static_cast<void>(m_link.SettleNext(START, {})), std::runtime_error);
    ExpectFound("SERIAL3");
    EXPECT_EQ(m_statusAtDisconnection, CameraStatus::Connecting);

    GetCamera("SERIAL3").SetOnWrite({});
    Connect("SERIAL3");
}

TEST_F(CCameraLinkTest, shouldGiveACameraItsValuesBackAndDisconnectItWhenItsCheckIsRemoved)
{
    Connect("SERIAL1");
    Connect("SERIAL3");
    m_link.Uncheck("SERIAL1");
    m_link.Uncheck("SERIAL3");

    // The first camera is gone before the task of the second one is taken.
    EXPECT_TRUE(m_link.SettleNext(START, {}));
    ExpectFound("SERIAL1");
    ExpectFirstValues("SERIAL1", 70.78);
    EXPECT_TRUE(GetCamera("SERIAL3").IsConnected());
    Settle();
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_THAT(GetEvents(), ElementsAre("[info] camera_connected camera=1MP_1", "[info] camera_connected camera=5MP_1",
                                         "[info] camera_disconnected camera=1MP_1", "[info] camera_disconnected camera=5MP_1"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraLinkTest, shouldGiveTheKeysOfASignalBackOnlyToACameraThatShotOnSignal)
{
    Connect("SERIAL1");
    Connect("SERIAL3");
    EXPECT_TRUE(m_roster.Use("SERIAL3", [](CCheckedCamera& camera) {
        EXPECT_TRUE(camera.Shoot(ShootingMode::OnSignal).has_value());
        EXPECT_TRUE(camera.Shoot(ShootingMode::Continuous).has_value());
    }));

    m_link.Uncheck("SERIAL1");
    m_link.Uncheck("SERIAL3");
    Settle();
    EXPECT_THAT(GetCamera("SERIAL1").GetCalls(), Contains("RestoreShooting On Line0"));
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), Contains("RestoreShooting On Line0 with keys"));
    ExpectFirstValues("SERIAL1", 70.78);
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_EQ(GetCamera("SERIAL3").GetSignalDeviceKey(), 0);
}

TEST_F(CCameraLinkTest, shouldDisconnectACameraThatDoesNotTakeItsValuesBack)
{
    Connect("SERIAL3");
    GetCamera("SERIAL3").SetTaskResult(CameraTask::RestoreShooting, std::unexpected{REFUSED});

    m_link.Uncheck("SERIAL3");
    Settle();
    ExpectFound("SERIAL3");
    EXPECT_THAT(GetEvents(), ElementsAre("[info] camera_connected camera=5MP_1", "[warning] camera_values_not_restored camera=5MP_1", "[info] camera_disconnected camera=5MP_1"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraLinkTest, shouldStopTheWhiteBalanceBeforeTheCameraGetsItsValuesBack)
{
    Connect("SERIAL3");
    GetCamera("SERIAL3").SetBalanceEnds(false);
    EXPECT_TRUE(m_roster.Use("SERIAL3", [](CCheckedCamera& camera) { EXPECT_TRUE(camera.StartBalance(START).has_value()); }));

    m_link.Uncheck("SERIAL3");
    Settle();
    const std::vector<std::string> calls = GetCamera("SERIAL3").GetCalls();
    const auto stopped = std::ranges::find(calls, "StopWhiteBalance");
    ASSERT_NE(stopped, calls.end());
    EXPECT_THAT(std::vector<std::string>(calls.begin(), stopped), Not(Contains(StartsWith("RestoreShooting"))));
    EXPECT_THAT(std::vector<std::string>(stopped, calls.end()), Contains("RestoreShooting On Line0"));
    ExpectFirstValues("SERIAL3", 21.95);
}

TEST_F(CCameraLinkTest, shouldRemoveTheNoticesOfACameraWhoseCheckIsRemoved)
{
    Connect("SERIAL1");
    const std::array<CameraNotice, 2> notices{CameraLost{.camera = GetCamera("SERIAL1").GetCamera()}, ImagesNotReceived{.camera = GetCamera("SERIAL1").GetCamera(), .lostCount = 5}};

    for (const CameraNotice& notice : notices)
    {
        Connect("SERIAL1");
        m_notices.Show(notice, "shown by the test");
        m_link.Uncheck("SERIAL3");
        EXPECT_NE(m_noticeObserver.GetVisible(), std::nullopt);
        m_link.Uncheck("SERIAL1");
        EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
        Settle();
    }
}

TEST_F(CCameraLinkTest, shouldKeepTheNoticesOfACameraWhoseCheckStays)
{
    Connect("SERIAL1");
    m_notices.Show(ImagesNotReceived{.camera = GetCamera("SERIAL1").GetCamera(), .lostCount = 5}, "shown by the test");
    ASSERT_TRUE(m_roster.Lend("SERIAL1", START, {}).has_value());

    m_link.Uncheck("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_NE(GetVisible<ImagesNotReceived>(), std::nullopt);
}

TEST_F(CCameraLinkTest, shouldEndTheConnectionOfALostCameraAndKeepTheCamera)
{
    Connect("SERIAL3");
    m_roster.MarkLost("SERIAL3", START);

    EXPECT_TRUE(m_link.SettleNext(START, {}));
    EXPECT_FALSE(GetCamera("SERIAL3").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Lost);
    EXPECT_FALSE(m_link.SettleNext(START, {}));
}

TEST_F(CCameraLinkTest, shouldLogThatALostCameraKeepsItsValuesWhenItsCheckIsRemoved)
{
    ConnectAndLose("SERIAL3");
    const size_t eventCount = GetEvents().size();

    m_link.Uncheck("SERIAL3");
    Settle(START + CCameraRoster::RETRY_INTERVAL);
    ExpectFound("SERIAL3");
    const std::vector<std::string> events = GetEvents();
    EXPECT_THAT(std::vector<std::string>(events.begin() + static_cast<std::ptrdiff_t>(eventCount), events.end()),
                ElementsAre("[warning] camera_values_not_restored camera=5MP_1", "[info] camera_disconnected camera=5MP_1"));
}

TEST_F(CCameraLinkTest, shouldGoOnWithALostCameraThatAnswersAgain)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetValue(CameraSetting::FrameRate, {.value = 21.95, .minimum = 0.06, .maximum = 21.95});
    GetCamera("SERIAL3").SetClockSync(false);
    GetCamera("SERIAL3").SetOpenTime(milliseconds{5'000});

    EXPECT_FALSE(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL - milliseconds{1}, {}));
    EXPECT_TRUE(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), Contains("Open 5000ms"));
    EXPECT_EQ(GetCamera("SERIAL3").GetValue(CameraSetting::FrameRate).value, 3.0);
    EXPECT_TRUE(GetCamera("SERIAL3").IsClockSyncOn());
    EXPECT_TRUE(GetCamera("SERIAL3").SendFrame({.receivedAt = START}));
    EXPECT_EQ(GetEvents().back(), "[info] camera_reconnected camera=5MP_1");
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);

    // What the camera gets back are the values from before the first connection.
    m_link.Uncheck("SERIAL3");
    Settle();
    ExpectFirstValues("SERIAL3", 21.95);
}

TEST_F(CCameraLinkTest, shouldLeaveALostCameraAsItIsWhenItDoesNotAnswerInTime)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetOpenTime(milliseconds{5'001});
    const size_t rosterCallCount = m_connected.GetRosterObserver().GetCalls().size();
    const size_t noticeCallCount = m_noticeObserver.GetCalls().size();
    const size_t lineCount = m_connected.GetLogger().GetLines().size();

    EXPECT_TRUE(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_FALSE(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Lost);
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(rosterCallCount));
    EXPECT_THAT(m_noticeObserver.GetCalls(), SizeIs(noticeCallCount));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), SizeIs(lineCount));

    GetCamera("SERIAL3").SetOpenTime(milliseconds{0});
    EXPECT_TRUE(m_link.SettleNext(START + 2 * CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
}

TEST_F(CCameraLinkTest, shouldTellWhichSettingsALostCameraDoesNotTakeAgain)
{
    ConnectAndLose("SERIAL3");
    // The camera has a frame rate of its own again, a little below the whole number that it was once given.
    GetCamera("SERIAL3").SetValue(CameraSetting::FrameRate, {.value = 11.9996, .minimum = 0.06, .maximum = 21.95});
    GetCamera("SERIAL3").SetValue(CameraSetting::Gain, {.value = 1.5, .minimum = 0.0, .maximum = 20.8});
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});

    Settle(START + CCameraRoster::RETRY_INTERVAL);
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    const std::optional<CameraValueNotChanged> notice = GetVisible<CameraValueNotChanged>();
    ASSERT_NE(notice, std::nullopt);
    EXPECT_EQ(notice->camera, GetCamera("SERIAL3").GetCamera());
    EXPECT_EQ(notice->setting, CameraSetting::FrameRate);
    EXPECT_EQ(notice->usedValue, 12.0);
    EXPECT_THAT(GetEvents(), Contains("[info] camera_reconnected camera=5MP_1"));
    EXPECT_THAT(GetEvents(), Contains(StartsWith("[error] camera_value_not_changed camera=5MP_1 name=gain_db used_value=1.5 cause=")));
    EXPECT_THAT(GetEvents(), Contains(StartsWith("[error] camera_value_not_changed camera=5MP_1 name=frames_per_second used_value=12 cause=")));
}

TEST_F(CCameraLinkTest, shouldTellWhichSettingsALostCameraDoesNotTakeAgainAlsoWhenNobodyCanUseIt)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetValue(CameraSetting::Gain, {.value = 1.5, .minimum = 0.0, .maximum = 20.8});
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    CLosingLogger logger{m_roster, "SERIAL3"};
    CCameraLink link{m_roster, m_notices, m_connected.GetNetwork(), m_connected.GetCameraObservers(), logger};

    EXPECT_TRUE(link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Lost);
    const std::optional<CameraValueNotChanged> notice = GetVisible<CameraValueNotChanged>();
    ASSERT_NE(notice, std::nullopt);
    EXPECT_EQ(notice->setting, CameraSetting::Gain);
    EXPECT_EQ(notice->usedValue, 1.5);
}

TEST_F(CCameraLinkTest, shouldOnlyLogThatALostCameraDoesNotMatchItsClockAgain)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetClockSync(false);
    GetCamera("SERIAL3").SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});
    const size_t eventCount = GetEvents().size();

    Settle(START + CCameraRoster::RETRY_INTERVAL);
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_TRUE(GetCamera("SERIAL3").SendFrame({.receivedAt = START}));
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    const std::vector<std::string> events = GetEvents();
    EXPECT_THAT(std::vector<std::string>(events.begin() + static_cast<std::ptrdiff_t>(eventCount), events.end()),
                ElementsAre("[info] camera_reconnected camera=5MP_1", "[warning] clock_sync_not_resent camera=5MP_1"));
}

TEST_F(CCameraLinkTest, shouldGiveUpALostCameraWhoseCheckIsRemovedDuringATry)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetOnOpen([this](const std::stop_token& stopToken) {
        m_link.Uncheck("SERIAL3");
        EXPECT_TRUE(stopToken.stop_requested());
    });

    Settle(START + CCameraRoster::RETRY_INTERVAL);
    ExpectFound("SERIAL3");
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    EXPECT_THAT(GetEvents(), Not(Contains(HasSubstr("camera_reconnected"))));
}

TEST_F(CCameraLinkTest, shouldDisconnectALostCameraWhoseCheckIsRemovedWhileItGetsItsValuesAgain)
{
    ConnectAndLose("SERIAL3");
    GetCamera("SERIAL3").SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    GetCamera("SERIAL3").SetOnWrite([this](CameraSetting, double) { m_link.Uncheck("SERIAL3"); });

    Settle(START + CCameraRoster::RETRY_INTERVAL);
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL3", 21.95);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    EXPECT_THAT(GetEvents(), Not(Contains(HasSubstr("camera_reconnected"))));
    EXPECT_EQ(GetEvents().back(), "[info] camera_disconnected camera=5MP_1");
}

TEST_F(CCameraLinkTest, shouldGiveUpALostCameraWhenTheProgramEnds)
{
    ConnectAndLose("SERIAL3");
    std::stop_source ended;
    GetCamera("SERIAL3").SetOnOpen([&ended](const std::stop_token& stopToken) {
        ended.request_stop();
        EXPECT_TRUE(stopToken.stop_requested());
    });

    static_cast<void>(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, ended.get_token()));
    EXPECT_FALSE(GetCamera("SERIAL3").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Lost);
}

TEST_F(CCameraLinkTest, shouldDisconnectAndConnectCamerasOnlyAfterASetHasEnded)
{
    Connect("SERIAL1");
    Connect("SERIAL2");
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    m_link.Uncheck("SERIAL1");
    m_link.Check("SERIAL3");
    EXPECT_FALSE(m_link.SettleNext(START, {}));
    EXPECT_TRUE(GetCamera("SERIAL1").IsConnected());
    EXPECT_THAT(GetCamera("SERIAL3").GetCalls(), IsEmpty());

    m_roster.EndSet(START);
    Settle();
    ExpectFound("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
}

TEST_F(CCameraLinkTest, shouldGoOnWithALostCameraButNotAddItToASetThatWasRequestedDuringTheTry)
{
    Connect("SERIAL1");
    ConnectAndLose("SERIAL3");
    std::optional<SetParty> party;
    GetCamera("SERIAL3").SetOnOpen([this, &party](const std::stop_token&) { party = m_roster.BeginSet(); });

    EXPECT_TRUE(m_link.SettleNext(START + CCameraRoster::RETRY_INTERVAL, {}));
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    ASSERT_TRUE(party.has_value());
    ASSERT_THAT(party->members, SizeIs(2));
    EXPECT_EQ(party->members[1].missing, MissingReason::NotConnected);
    EXPECT_TRUE(m_roster.UseSet([](std::span<CCheckedCamera* const> cameras) {
        ASSERT_THAT(cameras, SizeIs(1));
        EXPECT_EQ(cameras.front()->GetCamera().sSerialNumber, "SERIAL1");
    }));
}

/** @brief Four connected cameras at the end of the program. */
class CClosingTest : public CCameraLinkTest
{
protected:
    static constexpr std::array SERIAL_NUMBERS{"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL6"};

    void SetUp() override
    {
        for (const std::string sSerialNumber : SERIAL_NUMBERS)
        {
            m_frameRates.push_back(GetCamera(sSerialNumber).GetValue(CameraSetting::FrameRate).value);
            Connect(sSerialNumber);
        }
    }

    std::vector<double> m_frameRates; // Of the cameras before they were connected.
};

TEST_F(CClosingTest, shouldDisconnectAllCamerasSideBySide)
{
    std::atomic<size_t> disconnectingCount = 0;
    for (const std::string sSerialNumber : SERIAL_NUMBERS)
    {
        GetCamera(sSerialNumber).SetOnDisconnect([&disconnectingCount] {
            ++disconnectingCount;
            // One after the other, each but the last would wait in vain, and all of them together no longer than ctest lets them.
            EXPECT_TRUE(WaitUntil([&disconnectingCount] { return disconnectingCount == SERIAL_NUMBERS.size(); }, std::chrono::seconds{20}));
        });
    }

    m_link.CloseAll();
    for (size_t i = 0; i < SERIAL_NUMBERS.size(); ++i)
    {
        ExpectFound(SERIAL_NUMBERS.at(i));
        ExpectFirstValues(SERIAL_NUMBERS.at(i), m_frameRates.at(i));
    }
    const std::vector<std::string> events = GetEvents();
    EXPECT_THAT(std::vector<std::string>(events.end() - 4, events.end()),
                UnorderedElementsAre("[info] camera_disconnected camera=1MP_1", "[info] camera_disconnected camera=1MP_2", "[info] camera_disconnected camera=5MP_1", "[info] camera_disconnected camera=12MP_1"));
    EXPECT_FALSE(m_link.SettleNext(START, {}));
}

TEST_F(CClosingTest, shouldDisconnectAllCamerasAlsoWhenASetWasRequestedButNeverCaptured)
{
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    // Hangs when it waits for the set.
    m_link.CloseAll();
    for (size_t i = 0; i < SERIAL_NUMBERS.size(); ++i)
    {
        ExpectFound(SERIAL_NUMBERS.at(i));
        ExpectFirstValues(SERIAL_NUMBERS.at(i), m_frameRates.at(i));
    }
}

TEST_F(CClosingTest, shouldSendNothingMoreToACameraThatStopsAnswering)
{
    GetCamera("SERIAL3").SetResponding(false);
    const size_t callCount = GetCamera("SERIAL3").GetCalls().size();

    m_link.CloseAll();
    const std::vector<std::string> calls = GetCamera("SERIAL3").GetCalls();
    EXPECT_THAT(std::vector<std::string>(calls.begin() + static_cast<std::ptrdiff_t>(callCount), calls.end()), ElementsAre("RestoreShooting On Line0", "Disconnect"));
    EXPECT_THAT(GetEvents(), Contains("[warning] camera_values_not_restored camera=5MP_1"));
    ExpectFound("SERIAL3");
    ExpectFirstValues("SERIAL1", m_frameRates.front());
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CClosingTest, shouldDisconnectAllCamerasAlsoAfterAnUnexpectedError)
{
    GetCamera("SERIAL1").SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"thrown by the test"}; });

    EXPECT_THROW(m_link.CloseAll(), std::runtime_error);
    for (const std::string sSerialNumber : SERIAL_NUMBERS)
    {
        ExpectFound(sSerialNumber);
    }
    ExpectFirstValues("SERIAL6", m_frameRates.back());
}

TEST_F(CClosingTest, shouldLeaveNoTraceInACameraHoweverOftenItsCheckChanges)
{
    static constexpr size_t ROUNDS = 400;
    std::jthread linkThread{[this](const std::stop_token& stopToken) {
        while (!stopToken.stop_requested())
        {
            static_cast<void>(m_link.SettleNext(START, stopToken));
            std::this_thread::yield();
        }
        m_link.CloseAll();
    }};
    for (size_t i = 0; i < ROUNDS; ++i)
    {
        const std::string sSerialNumber = SERIAL_NUMBERS.at(i % SERIAL_NUMBERS.size());
        m_link.Uncheck(sSerialNumber);
        m_link.Check(sSerialNumber);
        std::this_thread::yield();
    }
    linkThread = {};

    for (size_t i = 0; i < SERIAL_NUMBERS.size(); ++i)
    {
        ExpectFound(SERIAL_NUMBERS.at(i));
        ExpectFirstValues(SERIAL_NUMBERS.at(i), m_frameRates.at(i));
    }
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Each(StartsWith("[info] ")));
}
