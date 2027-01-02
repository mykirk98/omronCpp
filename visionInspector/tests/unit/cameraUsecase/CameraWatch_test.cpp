#include "CameraWatch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraFrame.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeCameraWatchObserver.h"
#include "NetworkSurvey.h"
#include "Notice.h"

using std::chrono::milliseconds;
using std::chrono::minutes;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::Contains;
using testing::DoubleEq;
using testing::ElementsAre;
using testing::Eq;
using testing::Field;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::Matcher;
using testing::Optional;
using testing::SizeIs;
using testing::StartsWith;
using testing::VariantWith;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};

using VisibleNotice = std::optional<CameraNotice>;

/** @brief Match a notice of a type that says nothing more. */
template <typename OneNotice>
static Matcher<VisibleNotice> Is()
{
    return Optional(VariantWith<OneNotice>(testing::_));
}

/** @brief Match a notice of a type that says nothing more than which camera it is about. */
template <typename NoticeAboutCamera>
static Matcher<VisibleNotice> IsAbout(const std::string& sSerialNumber)
{
    return Optional(VariantWith<NoticeAboutCamera>(FieldsAre(Field(&CameraDescriptor::sSerialNumber, sSerialNumber))));
}

/** @brief Match the notice about the images that did not arrive from a camera. */
static Matcher<VisibleNotice> IsNotReceived(const std::string& sSerialNumber, uint64_t lostCount)
{
    return Optional(VariantWith<ImagesNotReceived>(FieldsAre(Field(&CameraDescriptor::sSerialNumber, sSerialNumber), lostCount)));
}

/** @brief Match the brightness of an image from `SendImage`, of which all pixels or none are clipped. */
static Matcher<std::optional<CameraBrightness>> IsBrightnessOf(const std::string& sSerialNumber, double clippedShare)
{
    return Optional(FieldsAre(sSerialNumber, Field(&Brightness::clippedShare, clippedShare)));
}

/** @brief The nine cameras, none of which is connected at first, and what a person sees of them. */
class CCameraWatchTest : public testing::Test
{
protected:
    /** @brief Let a connected camera send an image whose pixels all have one brightness. */
    void SendImage(const std::string& sSerialNumber, steady_clock::time_point receivedAt, int iLevel = 100)
    {
        ASSERT_TRUE(m_connected.GetCamera(sSerialNumber).SendFrame({.image = cv::Mat(2, 2, CV_8UC1, cv::Scalar::all(iLevel)), .receivedAt = receivedAt}));
    }

    /** @brief Connect to a camera that sends an image, give it to the inspection and take it back. */
    void LendAndReturn(const std::string& sSerialNumber, steady_clock::time_point returnedAt)
    {
        m_connected.Connect(sSerialNumber, START);
        SendImage(sSerialNumber, START);
        ASSERT_TRUE(m_roster.Lend(sSerialNumber, steady_clock::now(), std::stop_token{}));
        m_roster.Return(sSerialNumber, returnedAt);
    }

    /** @brief Let a connected color camera adjust its white balance. */
    void StartBalance(const std::string& sSerialNumber, steady_clock::time_point now)
    {
        ASSERT_TRUE(m_roster.Use(sSerialNumber, [now](CCheckedCamera& camera) { ASSERT_TRUE(camera.StartBalance(now)); }));
    }

    /** @brief Tell how a camera is doing. */
    [[nodiscard]] CameraStatus GetStatus(const std::string& sSerialNumber) const
    {
        return m_connected.GetRow(sSerialNumber).status;
    }

    /** @brief Look at a camera after an image that shows how many others did not arrive since the connection, and get the number that a person sees. */
    [[nodiscard]] uint64_t LookAfterLoss(const std::string& sSerialNumber, uint64_t lostCount, steady_clock::time_point now)
    {
        m_connected.GetCamera(sSerialNumber).SetLostFrameCount(lostCount);
        SendImage(sSerialNumber, now);
        const std::vector<CameraStats> cameras = Look(now).cameras;
        const auto found = std::ranges::find(cameras, sSerialNumber, &CameraStats::sSerialNumber);
        return found == cameras.end() ? 0 : found->lostCount;
    }

    /** @brief Look once and get how well the images arrived. */
    [[nodiscard]] StatsCall Look(steady_clock::time_point now)
    {
        m_watch.Tick(now);
        return m_observer.GetStatsCalls().back();
    }

    CConnectedRoster m_connected;
    CCameraRoster& m_roster = m_connected.GetRoster();
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_connected.GetLogger()};
    CFakeCameraWatchObserver m_observer;
    CCameraWatch m_watch{m_roster, m_notices, m_observer};
};

TEST_F(CCameraWatchTest, shouldTellHalfOfTheImagesOfTheLastTwoSecondsAsImagesPerSecond)
{
    m_connected.Connect("SERIAL1", START);
    for (const milliseconds time : {milliseconds{1000}, milliseconds{1001}, milliseconds{2000}, milliseconds{3000}})
    {
        SendImage("SERIAL1", START + time);
    }

    EXPECT_THAT(Look(START + seconds{3}).cameras, ElementsAre(FieldsAre("SERIAL1", 1.5, 0)));
}

TEST_F(CCameraWatchTest, shouldNotCountImagesThatArrivedAfterTheTimeOfALateLook)
{
    m_connected.Connect("SERIAL1", START);
    for (const milliseconds time : {milliseconds{1500}, milliseconds{2000}, milliseconds{2001}, milliseconds{2500}, milliseconds{3000}})
    {
        SendImage("SERIAL1", START + time);
    }

    EXPECT_THAT(Look(START + seconds{2}).cameras, ElementsAre(FieldsAre("SERIAL1", 1.0, 0)));
}

TEST_F(CCameraWatchTest, shouldTellEveryConnectedCameraInTheOrderOfTheListAndNoOther)
{
    for (const std::string sSerialNumber : {"SERIAL7", "SERIAL2", "SERIAL4"})
    {
        m_connected.Connect(sSerialNumber, START);
    }
    ASSERT_TRUE(m_roster.Lend("SERIAL2", steady_clock::now(), std::stop_token{}));

    EXPECT_THAT(Look(START).cameras, ElementsAre(FieldsAre("SERIAL4", 0.0, 0), FieldsAre("SERIAL7", 0.0, 0)));
}

TEST_F(CCameraWatchTest, shouldNotTellANumberThatCannotBeWhenImagesArriveWhileItCounts)
{
    static constexpr int IMAGE_COUNT = 9000;
    m_connected.Connect("SERIAL1", START);
    std::atomic<bool> bSending = true;
    const std::jthread sender{[this, &bSending] {
        for (int i = 1; i <= IMAGE_COUNT; ++i)
        {
            SendImage("SERIAL1", START + milliseconds{i});
        }
        bSending = false;
    }};

    while (bSending)
    {
        m_watch.Tick(START);
    }

    double fastest = 0.0;
    for (const StatsCall& call : m_observer.GetStatsCalls())
    {
        fastest = std::max(fastest, call.cameras.at(0).receivedPerSecond);
    }
    EXPECT_LE(fastest, IMAGE_COUNT / 2.0);
}

TEST_F(CCameraWatchTest, shouldTellHowManyImagesDidNotArriveAndTellAPersonWhenThereAreMore)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);
    EXPECT_THAT(Look(START).cameras, ElementsAre(FieldsAre("SERIAL1", 0.0, 0), FieldsAre("SERIAL2", 0.0, 0)));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    m_connected.GetCamera("SERIAL2").SetLostFrameCount(3);

    EXPECT_THAT(Look(START).cameras, ElementsAre(FieldsAre("SERIAL1", 0.0, 0), FieldsAre("SERIAL2", 0.0, 3)));
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL2", 3));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(StartsWith("[warning] images_not_received camera=1MP_2 lost_count=3 cause=")));
}

TEST_F(CCameraWatchTest, shouldNotTellAPersonAgainUntilMoreImagesDoNotArrive)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);
    m_watch.Tick(START);
    m_notices.Dismiss();

    m_watch.Tick(START);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);

    m_connected.GetCamera("SERIAL1").SetLostFrameCount(4);
    m_watch.Tick(START);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 4));
}

TEST_F(CCameraWatchTest, shouldNotHideAnotherNoticeWithTheImagesThatDidNotArrive)
{
    m_connected.Connect("SERIAL1", START);
    m_notices.ShowLogged(CameraNotFound{});
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);
    m_watch.Tick(START);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Is<CameraNotFound>());

    m_notices.Dismiss();
    m_watch.Tick(START);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);

    m_connected.GetCamera("SERIAL1").SetLostFrameCount(4);
    m_watch.Tick(START);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 4));
}

TEST_F(CCameraWatchTest, shouldNotTellAPersonAboutTwoImagesInTenSeconds)
{
    m_connected.Connect("SERIAL1", START);

    EXPECT_EQ(LookAfterLoss("SERIAL1", 1, START), 1);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 1, START + seconds{4}), 1);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 2, START + seconds{8}), 2);
    // The first one was ten seconds ago.
    EXPECT_EQ(LookAfterLoss("SERIAL1", 3, START + CCameraWatch::LOSS_WINDOW), 3);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    EXPECT_EQ(LookAfterLoss("SERIAL1", 4, START + seconds{11}), 4);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 4));
}

TEST_F(CCameraWatchTest, shouldKeepTheNumberInAVisibleNoticeEqualToTheOneOfTheCamera)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 5, START), 5);
    ASSERT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 5));
    const std::vector<std::string> lines = m_connected.GetLogger().GetLines();

    // One more long after the others, which alone would be no reason to tell a person.
    SendImage("SERIAL2", START + minutes{1});
    EXPECT_EQ(LookAfterLoss("SERIAL1", 6, START + minutes{1}), 6);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 6));
    EXPECT_EQ(LookAfterLoss("SERIAL2", 1, START + minutes{1}), 1);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 6));

    // The inspection lost some too, which the camera tells when it is back.
    ASSERT_TRUE(m_roster.Lend("SERIAL1", steady_clock::now(), std::stop_token{}));
    m_roster.Return("SERIAL1", START + minutes{1} + seconds{1});
    EXPECT_EQ(LookAfterLoss("SERIAL1", 10, START + minutes{1} + seconds{1}), 10);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 10));
    EXPECT_EQ(m_connected.GetLogger().GetLines(), lines);
}

TEST_F(CCameraWatchTest, shouldNotAddUpRareImagesOverALongTime)
{
    m_connected.Connect("SERIAL1", START);

    for (int i = 1; i <= 1000; ++i)
    {
        static_cast<void>(LookAfterLoss("SERIAL1", static_cast<uint64_t>(i), START + i * CCameraWatch::LOSS_WINDOW / 2));
    }

    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraWatchTest, shouldNotAddUpTheImagesOfTwoCameras)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);

    EXPECT_EQ(LookAfterLoss("SERIAL1", 2, START), 2);
    EXPECT_EQ(LookAfterLoss("SERIAL2", 2, START), 2);

    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraWatchTest, shouldTellAPersonAboutFewerImagesThanBeforeWhenTheyAreCountedFromZeroAgain)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(5);
    m_watch.Tick(START);
    ASSERT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera& camera) { camera.ResetLostCount(START); }));
    m_notices.ResolveImagesNotReceived("SERIAL1");

    EXPECT_EQ(LookAfterLoss("SERIAL1", 6, START + milliseconds{400}), 0);

    EXPECT_EQ(LookAfterLoss("SERIAL1", 8, START + CCheckedCamera::LATE_LOSS_TIME), 2);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 9, START + CCheckedCamera::LATE_LOSS_TIME + seconds{1}), 3);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 3));
}

TEST_F(CCameraWatchTest, shouldNotTellAPersonThatImagesAreCountedFromZeroAgain)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(5);
    m_watch.Tick(START);
    ASSERT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera& camera) { camera.ResetLostCount(START); }));
    m_notices.ResolveImagesNotReceived("SERIAL1");

    EXPECT_THAT(Look(START).cameras, ElementsAre(FieldsAre("SERIAL1", 0.0, 0)));
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CCameraWatchTest, shouldNotTellAPersonAboutImagesFromBeforeOrDuringAnInspection)
{
    static constexpr steady_clock::time_point BACK = START + seconds{5};
    m_connected.Connect("SERIAL1", START);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 2, START), 2);
    ASSERT_TRUE(m_roster.Lend("SERIAL1", steady_clock::now(), std::stop_token{}));
    m_watch.Tick(START);
    m_roster.Return("SERIAL1", BACK);

    // Four of them got lost during the inspection, which can take hours, and one or two since then.
    EXPECT_EQ(LookAfterLoss("SERIAL1", 6, BACK), 6);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 8, BACK + seconds{1}), 8);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    EXPECT_EQ(LookAfterLoss("SERIAL1", 9, BACK + seconds{2}), 9);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 9));
}

TEST_F(CCameraWatchTest, shouldNotTellAPersonAboutImagesFromBeforeOrDuringASet)
{
    static constexpr steady_clock::time_point DONE = START + seconds{2};
    m_connected.Connect("SERIAL1", START);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 2, START), 2);
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    m_roster.EndSet(DONE);

    EXPECT_EQ(LookAfterLoss("SERIAL1", 6, DONE), 6);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 8, DONE + seconds{1}), 8);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    EXPECT_EQ(LookAfterLoss("SERIAL1", 9, DONE + seconds{2}), 9);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 9));
}

TEST_F(CCameraWatchTest, shouldCountFromZeroWhenACameraIsCheckedAgain)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(5);
    m_watch.Tick(START);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    m_notices.ResolveImagesNotReceived("SERIAL1");
    m_connected.Settle(START);
    m_connected.Connect("SERIAL1", START + seconds{1});

    EXPECT_EQ(LookAfterLoss("SERIAL1", 2, START + seconds{1}), 2);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
    EXPECT_EQ(LookAfterLoss("SERIAL1", 3, START + seconds{2}), 3);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 3));
}

TEST_F(CCameraWatchTest, shouldLoseACameraAfterFiveSecondsWithoutAnImage)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);
    SendImage("SERIAL1", START + seconds{1});
    SendImage("SERIAL2", START + seconds{2});

    m_watch.Tick(START + milliseconds{5900});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    m_watch.Tick(START + seconds{6});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connected);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsAbout<CameraLost>("SERIAL1"));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(StartsWith("[error] camera_lost camera=1MP_1 cause=")));
}

TEST_F(CCameraWatchTest, shouldTellNothingMoreAboutACameraAsSoonAsItIsLost)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);
    SendImage("SERIAL1", START);

    const StatsCall stats = Look(START + seconds{5});

    EXPECT_THAT(stats.cameras, IsEmpty());
    EXPECT_THAT(stats.ports, IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsAbout<CameraLost>("SERIAL1")));

    m_watch.Tick(START + seconds{6});
    EXPECT_THAT(m_noticeObserver.GetCalls(), SizeIs(1));
}

TEST_F(CCameraWatchTest, shouldWaitFiveSecondsForTheFirstImageOfANewConnection)
{
    m_connected.Connect("SERIAL1", START);

    m_watch.Tick(START + milliseconds{4900});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);

    m_watch.Tick(START + seconds{5});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
}

TEST_F(CCameraWatchTest, shouldWaitFiveSecondsForAnImageAfterACameraIsConnectedAgain)
{
    static constexpr steady_clock::time_point AGAIN = START + seconds{15};
    m_connected.Connect("SERIAL1", START);
    SendImage("SERIAL1", START);
    m_watch.Tick(START + seconds{5});
    ASSERT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    m_connected.Settle(AGAIN);
    ASSERT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);

    m_watch.Tick(AGAIN);
    m_watch.Tick(AGAIN + milliseconds{4900});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);

    m_watch.Tick(AGAIN + seconds{5});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
}

TEST_F(CCameraWatchTest, shouldTellAPersonAboutAsManyImagesAsBeforeTheLossOfACamera)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);
    m_watch.Tick(START);
    m_watch.Tick(START + seconds{5});
    m_connected.Settle(START + seconds{15});
    m_notices.ResolveCameraLost("SERIAL1");
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);

    m_watch.Tick(START + seconds{15});

    EXPECT_THAT(m_noticeObserver.GetVisible(), IsNotReceived("SERIAL1", 3));
}

TEST_F(CCameraWatchTest, shouldKeepACameraFromTheInspectionThatSendsAnImageWithinFiveSeconds)
{
    static constexpr steady_clock::time_point RETURNED = START + seconds{60};
    LendAndReturn("SERIAL1", RETURNED);
    m_watch.Tick(RETURNED + milliseconds{4900});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    SendImage("SERIAL1", RETURNED + milliseconds{4950});

    m_watch.Tick(RETURNED + seconds{5});

    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraWatchTest, shouldLoseACameraFromTheInspectionThatSendsNoImageForFiveSeconds)
{
    static constexpr steady_clock::time_point RETURNED = START + seconds{60};
    LendAndReturn("SERIAL1", RETURNED);

    m_watch.Tick(RETURNED + seconds{5});

    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_THAT(m_noticeObserver.GetVisible(), IsAbout<CameraLost>("SERIAL1"));
}

TEST_F(CCameraWatchTest, shouldKeepACameraThatWasConnectedAfterTheTimeOfALateLook)
{
    m_connected.Connect("SERIAL1", START);

    m_watch.Tick(START - seconds{1});

    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
}

TEST_F(CCameraWatchTest, shouldTellNothingWhileASetIsCaptured)
{
    m_connected.Connect("SERIAL1", START);
    SendImage("SERIAL1", START);
    m_watch.Tick(START);
    ASSERT_THAT(m_observer.GetStatsCalls(), SizeIs(1));
    ASSERT_THAT(m_observer.GetBrightnessCalls(), SizeIs(1));
    m_connected.GetCamera("SERIAL1").SetLostFrameCount(3);
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    m_watch.Tick(START + seconds{1});
    EXPECT_TRUE(m_roster.UseSet([this](std::span<CCheckedCamera* const>) { m_watch.Tick(START + seconds{6}); }));
    EXPECT_THAT(m_observer.GetStatsCalls(), SizeIs(1));
    EXPECT_THAT(m_observer.GetBrightnessCalls(), SizeIs(1));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);

    m_roster.EndSet(START + seconds{6});
    EXPECT_THAT(Look(START + seconds{6}).cameras, ElementsAre(FieldsAre("SERIAL1", 0.0, 3)));
}

TEST_F(CCameraWatchTest, shouldWaitFiveSecondsForAnImageAfterASet)
{
    static constexpr steady_clock::time_point DONE = START + seconds{6};
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);
    SendImage("SERIAL1", START);
    SendImage("SERIAL2", START);
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    m_roster.EndSet(DONE);

    m_watch.Tick(DONE);
    m_watch.Tick(DONE + milliseconds{4900});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connected);
    SendImage("SERIAL2", DONE + milliseconds{4950});

    m_watch.Tick(DONE + seconds{5});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connected);
}

TEST_F(CCameraWatchTest, shouldTellAPersonOnceWhenTheWhiteBalanceTakesTwoMinutes)
{
    m_connected.Connect("SERIAL3", START);
    m_connected.GetCamera("SERIAL3").SetBalanceEnds(false);
    StartBalance("SERIAL3", START);

    SendImage("SERIAL3", START + milliseconds{119'900});
    m_watch.Tick(START + milliseconds{119'900});
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    m_watch.Tick(START + seconds{120});
    m_watch.Tick(START + milliseconds{120'250});
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsAbout<WhiteBalanceNotDone>("SERIAL3")));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(StartsWith("[warning] white_balance_not_done camera=5MP_1 cause=")));
}

TEST_F(CCameraWatchTest, shouldTellNobodyButTheScreenWhenTheWhiteBalanceIsDone)
{
    m_connected.Connect("SERIAL3", START);
    m_connected.GetCamera("SERIAL3").SetBalanced(31.0, 87.0);
    StartBalance("SERIAL3", START);

    m_watch.Tick(START + seconds{1});

    const SettingsChangedCall last = m_connected.GetSettingsObserver().GetCalls().back();
    EXPECT_FALSE(last.bBalancing);
    EXPECT_EQ(last.settings.balance.value().red.value, 31.0);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraWatchTest, shouldAddUpWhatTheConnectedCamerasOfEachPortSentInTheLastTwoSeconds)
{
    // Images of 1,555,200 bytes, 5,013,504 bytes and 12,288,000 bytes.
    for (const std::string sSerialNumber : {"SERIAL7", "SERIAL1", "SERIAL3"})
    {
        m_connected.Connect(sSerialNumber, START);
    }
    SendImage("SERIAL1", START + seconds{1});
    SendImage("SERIAL1", START + seconds{2});
    SendImage("SERIAL1", START + seconds{3});
    SendImage("SERIAL3", START + seconds{3});

    EXPECT_THAT(Look(START + seconds{3}).ports, ElementsAre(FieldsAre(1, DoubleEq(12.4416 + 20.054016), Optional(1000.0)),
                                                            FieldsAre(2, 0.0, Optional(1000.0))));

    SendImage("SERIAL7", START + seconds{4});
    EXPECT_THAT(Look(START + seconds{4}).ports, ElementsAre(FieldsAre(1, DoubleEq(6.2208 + 20.054016), Optional(1000.0)),
                                                            FieldsAre(2, DoubleEq(49.152), Optional(1000.0))));
}

TEST_F(CCameraWatchTest, shouldTellOnlyPortsWithAConnectedCamera)
{
    EXPECT_THAT(Look(START).cameras, IsEmpty());
    EXPECT_THAT(Look(START).ports, IsEmpty());

    m_connected.Connect("SERIAL8", START);

    EXPECT_THAT(Look(START).ports, ElementsAre(Field(&PortLoad::iPortNumber, 2)));
}

TEST_F(CCameraWatchTest, shouldTellNoLimitForAPortWhoseSpeedIsNotKnown)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    for (PortInfo& port : survey.ports)
    {
        port.linkBitsPerSecond.reset();
    }
    m_roster.ReplaceFound(survey);
    m_connected.Connect("SERIAL1", START);

    EXPECT_THAT(Look(START).ports, ElementsAre(FieldsAre(1, 0.0, std::nullopt)));
}

TEST_F(CCameraWatchTest, shouldMeasureTheNewestImageOfTheSelectedCamera)
{
    m_connected.Connect("SERIAL1", START);
    m_connected.Connect("SERIAL2", START);
    m_roster.Select("SERIAL1");
    SendImage("SERIAL1", START, 100);
    SendImage("SERIAL1", START, 255);
    SendImage("SERIAL2", START, 100);

    m_watch.Tick(START);

    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(IsBrightnessOf("SERIAL1", 1.0)));
}

TEST_F(CCameraWatchTest, shouldMeasureEachImageOnce)
{
    m_connected.Connect("SERIAL1", START);
    SendImage("SERIAL1", START, 255);
    m_watch.Tick(START);
    m_watch.Tick(START);
    EXPECT_THAT(m_observer.GetBrightnessCalls(), SizeIs(1));

    SendImage("SERIAL1", START, 100);
    m_watch.Tick(START);
    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(IsBrightnessOf("SERIAL1", 1.0), IsBrightnessOf("SERIAL1", 0.0)));
}

TEST_F(CCameraWatchTest, shouldMeasureTheImageOfAnotherCameraThatHasTheSameNumber)
{
    m_connected.Connect("SERIAL2", START);
    m_connected.Connect("SERIAL1", START);
    SendImage("SERIAL1", START, 255);
    SendImage("SERIAL2", START, 100);
    m_watch.Tick(START);

    m_roster.Select("SERIAL2");
    m_watch.Tick(START);

    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(IsBrightnessOf("SERIAL1", 1.0), IsBrightnessOf("SERIAL2", 0.0)));
}

TEST_F(CCameraWatchTest, shouldTellOnceThatThereIsNoBrightnessUntilTheSelectedCameraSendsAnImage)
{
    m_watch.Tick(START);
    m_roster.Select("SERIAL1");
    m_watch.Tick(START);
    m_connected.Connect("SERIAL1", START);
    m_watch.Tick(START);
    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(Eq(std::nullopt)));

    SendImage("SERIAL1", START, 255);
    m_watch.Tick(START);
    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(Eq(std::nullopt), IsBrightnessOf("SERIAL1", 1.0)));
}

TEST_F(CCameraWatchTest, shouldTellOnceThatThereIsNoBrightnessWhenTheSelectedCameraIsLost)
{
    m_connected.Connect("SERIAL1", START);
    SendImage("SERIAL1", START, 255);
    m_watch.Tick(START);

    m_watch.Tick(START + seconds{5});
    m_watch.Tick(START + seconds{6});

    EXPECT_THAT(m_observer.GetBrightnessCalls(), ElementsAre(IsBrightnessOf("SERIAL1", 1.0), Eq(std::nullopt)));
}
