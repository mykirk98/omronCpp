#include "CheckedCamera.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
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
#include "CameraSettings.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeFrameObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FrameFeed.h"
#include "ILiveCamera.h"
#include "WaitUntil.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::AnyOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::IsEmpty;
using testing::Not;
using testing::SizeIs;
using testing::StartsWith;

static const CameraDescriptor CAMERA{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-C", .sTableName = "Front"};
static const CameraFormat COLOR_FORMAT{.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Bayer8, .sPixelFormat = "BayerRG8", .bytesPerFrame = 5'013'504};
static const CameraFormat GREY_FORMAT{.iWidth = 1440, .iHeight = 1080, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 1'555'200};
static const ShootingSetup FIRST_SHOOTING{.sMode = "On", .sSignalSource = "Line0", .signalGroupKey = 3, .signalGroupMask = 4};
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused by the test"};
static const CameraError SILENT{.kind = CameraErrorKind::TimedOut, .sCause = "no answer in the test"};
static constexpr steady_clock::time_point START{std::chrono::hours{1}};

/** @brief Tell how something ended, or nothing when it worked. */
template <typename Value>
static std::optional<CameraErrorKind> GetErrorKind(const std::expected<Value, CameraError>& result)
{
    return result ? std::nullopt : std::optional{result.error().kind};
}

/** @brief One camera, whose table name is `Front`. */
class CCheckedCameraTest : public testing::Test
{
protected:
    /** @brief Connect to the camera, which has to work. */
    [[nodiscard]] std::unique_ptr<ILiveCamera> Connect()
    {
        std::expected<std::unique_ptr<ILiveCamera>, CameraError> result = m_fake.Open(seconds{30}, std::stop_token{});
        if (!result)
        {
            ADD_FAILURE() << result.error().sCause;
            return nullptr;
        }

        return std::move(*result);
    }

    /** @brief Take the camera over, whether that works or not. */
    [[nodiscard]] std::expected<std::unique_ptr<CCheckedCamera>, CameraError> TryCheck()
    {
        return CCheckedCamera::Create(CAMERA, Connect(), {.settings = m_settingsObserver, .frames = m_frameObserver}, m_logger);
    }

    /** @brief Take the camera over, which has to work. */
    [[nodiscard]] std::unique_ptr<CCheckedCamera> Check()
    {
        return TryCheck().value();
    }

    /** @brief Get what was done with the camera after a number of calls. */
    [[nodiscard]] std::vector<std::string> GetCallsAfter(size_t count) const
    {
        const std::vector<std::string> calls = m_fake.GetCalls();
        return {calls.begin() + static_cast<std::ptrdiff_t>(count), calls.end()};
    }

    /** @brief Get what was done with the camera first after a number of calls, or nothing. */
    [[nodiscard]] std::string GetFirstCallAfter(size_t count) const
    {
        const std::vector<std::string> calls = GetCallsAfter(count);
        return calls.empty() ? std::string{} : calls.front();
    }

    /** @brief Let the camera, which shoots `Continuous`, send an image that shows how many others got lost. */
    void ShowLoss(uint64_t lostCount, steady_clock::time_point receivedAt)
    {
        m_fake.SetLostFrameCount(lostCount);
        ASSERT_TRUE(m_fake.SendFrame({.image = cv::Mat(2, 2, CV_8UC3), .receivedAt = receivedAt}));
    }

    CFakeLiveCamera m_fake{CAMERA, COLOR_FORMAT};
    CFakeCameraSettingsObserver m_settingsObserver;
    CFakeFrameObserver m_frameObserver;
    CFakeLogger m_logger;
};

TEST_F(CCheckedCameraTest, shouldReadTheValuesAndTheirRangesWithoutChangingTheCamera)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    EXPECT_EQ(pCamera->GetCamera(), CAMERA);
    EXPECT_EQ(pCamera->GetFormat(), COLOR_FORMAT);
    EXPECT_EQ(pCamera->GetSettings().exposure, m_fake.GetValue(CameraSetting::Exposure));
    EXPECT_EQ(pCamera->GetSettings().gain, m_fake.GetValue(CameraSetting::Gain));
    EXPECT_EQ(pCamera->GetSettings().frameRate, m_fake.GetValue(CameraSetting::FrameRate));
    EXPECT_EQ(pCamera->GetSettings().balance.value().red, m_fake.GetValue(CameraSetting::BalanceRed));
    EXPECT_EQ(pCamera->GetSettings().balance.value().blue, m_fake.GetValue(CameraSetting::BalanceBlue));
    EXPECT_THAT(m_fake.GetCalls(), Each(AnyOf(StartsWith("Open "), StartsWith("Read"))));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CCheckedCameraTest, shouldTellTheFirstValuesOnce)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    const std::vector<SettingsChangedCall> calls = m_settingsObserver.GetCalls();
    ASSERT_THAT(calls, SizeIs(1));
    EXPECT_EQ(calls[0].sSerialNumber, "SERIAL1");
    EXPECT_EQ(calls[0].settings, pCamera->GetSettings());
    EXPECT_FALSE(calls[0].bBalancing);
}

TEST_F(CCheckedCameraTest, shouldHaveNoWhiteBalanceWhenTheCameraIsGrey)
{
    m_fake.SetFormat(GREY_FORMAT);

    EXPECT_EQ(Check()->GetSettings().balance, std::nullopt);
}

TEST_F(CCheckedCameraTest, shouldDisconnectACameraWhoseValuesCannotBeRead)
{
    for (const CameraTask task : {CameraTask::ReadShooting, CameraTask::ReadClockSync})
    {
        m_fake.SetTaskResult(task, std::unexpected{SILENT});
        EXPECT_EQ(GetErrorKind(TryCheck()), CameraErrorKind::TimedOut);
        EXPECT_FALSE(m_fake.IsConnected());
        m_fake.SetTaskResult(task, {});
    }

    for (const CameraSetting setting : {CameraSetting::Exposure, CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue})
    {
        m_fake.SetReadResult(setting, std::unexpected{REFUSED});
        EXPECT_EQ(GetErrorKind(TryCheck()), CameraErrorKind::Failed);
        EXPECT_FALSE(m_fake.IsConnected());
        m_fake.SetReadResult(setting, {});
    }

    EXPECT_THAT(m_settingsObserver.GetCalls(), IsEmpty());
}

TEST_F(CCheckedCameraTest, shouldTellAllValuesThatTheCameraUsesAfterAChange)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    // The camera cannot send more images than fit between two exposures.
    m_fake.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double exposureMs) { return SettingValue{.value = 1000.0 / exposureMs, .minimum = 0.06, .maximum = 1000.0 / exposureMs}; });

    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::Exposure, 500.0, ChangedBy::User)), std::nullopt);
    EXPECT_EQ(pCamera->GetSettings().exposure.value, 500.0);
    EXPECT_EQ(pCamera->GetSettings().frameRate, (SettingValue{.value = 2.0, .minimum = 0.06, .maximum = 2.0}));
    const std::vector<SettingsChangedCall> calls = m_settingsObserver.GetCalls();
    ASSERT_THAT(calls, SizeIs(2));
    EXPECT_EQ(calls[1].sSerialNumber, "SERIAL1");
    EXPECT_EQ(calls[1].settings, pCamera->GetSettings());
    EXPECT_FALSE(calls[1].bBalancing);
}

TEST_F(CCheckedCameraTest, shouldLogEachChangeWithTheValueThatTheCameraReallyUses)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetFollower(CameraSetting::FrameRate, CameraSetting::FrameRate, [](double) { return SettingValue{.value = 2.99994, .minimum = 0.06, .maximum = 20.0}; });

    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    static_cast<void>(pCamera->Change(CameraSetting::Exposure, 9.5, ChangedBy::User));
    static_cast<void>(pCamera->Change(CameraSetting::Exposure, 9.5, ChangedBy::User));
    static_cast<void>(pCamera->Change(CameraSetting::BalanceBlue, 90.0, ChangedBy::User));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=frames_per_second from=20 to=2.99994 by=program",
                                                 "[info] camera_value_changed camera=Front name=exposure_ms from=10 to=9.5 by=user",
                                                 "[info] camera_value_changed camera=Front name=balance_blue from=94 to=90 by=user"));
}

TEST_F(CCheckedCameraTest, shouldTellWhatTheCameraUsesWhenItRefusesAValue)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    m_fake.SetValue(CameraSetting::Gain, {.value = 1.5, .minimum = 0.0, .maximum = 18.0});

    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::Gain, 6.0, ChangedBy::User)), CameraErrorKind::Failed);
    EXPECT_EQ(pCamera->GetSettings().gain, (SettingValue{.value = 1.5, .minimum = 0.0, .maximum = 18.0}));
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings, pCamera->GetSettings());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CCheckedCameraTest, shouldSendNothingMoreToACameraThatDoesNotAnswerAChange)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    const size_t callCount = m_fake.GetCalls().size();
    m_fake.SetResponding(false);

    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::Exposure, 5.0, ChangedBy::User)), CameraErrorKind::TimedOut);
    EXPECT_THAT(GetCallsAfter(callCount), ElementsAre("Write Exposure 5"));
    EXPECT_EQ(pCamera->GetSettings().exposure.value, 10.0);
    // The screen shows the value that a person chose until it hears of another one.
    ASSERT_THAT(m_settingsObserver.GetCalls(), SizeIs(2));
    EXPECT_EQ(m_settingsObserver.GetCalls()[1].settings, pCamera->GetSettings());
}

TEST_F(CCheckedCameraTest, shouldKnowAValueThatTheCameraTookBeforeItStoppedAnswering)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetReadResult(CameraSetting::Exposure, std::unexpected{SILENT});

    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::Exposure, 5.0, ChangedBy::User)), CameraErrorKind::TimedOut);
    EXPECT_EQ(pCamera->GetSettings().exposure.value, 5.0);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=exposure_ms from=10 to=5 by=user"));
}

TEST_F(CCheckedCameraTest, shouldPassOnTheImagesOfACameraThatShootsContinuously)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    const CameraFrame frame{.image = cv::Mat(2, 3, CV_8UC3, cv::Scalar::all(7)), .receivedAt = START};

    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), std::nullopt);
    EXPECT_TRUE(m_fake.SendFrame(frame));
    EXPECT_EQ(pCamera->GetFeed().GetLatest().image.data, frame.image.data);
    EXPECT_EQ(pCamera->GetFeed().GetLastArrival(), START);
    EXPECT_EQ(m_frameObserver.GetCount("SERIAL1"), 1);
    EXPECT_EQ(m_frameObserver.GetLatest("SERIAL1").data, frame.image.data);
}

TEST_F(CCheckedCameraTest, shouldKeepRequestedImagesOutOfTheFeed)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    const cv::Mat requested(2, 3, CV_8UC3, cv::Scalar::all(9));
    m_fake.SetAnswer([&requested](size_t) { return CameraFrame{.image = requested, .receivedAt = START}; });
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START});

    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::OnRequest)), std::nullopt);
    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), std::nullopt);
    m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START});
    const std::expected<CameraFrame, CameraError> frame = pCamera->WaitForImage(seconds{5});
    ASSERT_EQ(GetErrorKind(frame), std::nullopt);
    EXPECT_EQ(frame->image.data, requested.data);
    EXPECT_EQ(m_fake.GetCalls().back(), "WaitForImage 5000ms");
    EXPECT_EQ(pCamera->GetFeed().GetLatest().number, 1);
    EXPECT_EQ(m_frameObserver.GetCount("SERIAL1"), 1);
    // Only one image comes for a request.
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
}

TEST_F(CCheckedCameraTest, shouldLogWhenTheCameraCapturesInItsOwnWords)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    static_cast<void>(pCamera->Shoot(ShootingMode::OnRequest));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=shooting_mode from=\"On Line0\" to=\"Off Line0\" by=program",
                                                 "[info] camera_value_changed camera=Front name=shooting_mode from=\"Off Line0\" to=\"On Software\" by=program"));
}

TEST_F(CCheckedCameraTest, shouldGiveTheImageOfASignalOnlyToTheCallerThatWaits)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));

    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::OnSignal)), std::nullopt);
    EXPECT_FALSE(m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START}));
    m_fake.ReceiveSignal(START, 0);
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), std::nullopt);
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
    EXPECT_EQ(pCamera->GetFeed().GetLatest().number, 0);
}

TEST_F(CCheckedCameraTest, shouldLogNoKeyOfASignal)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    static_cast<void>(pCamera->Shoot(ShootingMode::OnSignal));
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=shooting_mode from=\"On Line0\" to=\"On Action0\" by=program",
                                                 "[info] camera_value_changed camera=Front name=shooting_mode from=\"On Action0\" to=\"On Line0\" by=program"));
}

TEST_F(CCheckedCameraTest, shouldTellWhyTheCameraDoesNotShoot)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetTaskResult(CameraTask::Shoot, std::unexpected{REFUSED});

    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), CameraErrorKind::Failed);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CCheckedCameraTest, shouldShootAlsoWhenTheCameraDoesNotTellHow)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    m_fake.SetTaskResult(CameraTask::ReadShooting, std::unexpected{REFUSED});
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), std::nullopt);
    m_fake.SetTaskResult(CameraTask::ReadShooting, std::unexpected{SILENT});
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), CameraErrorKind::TimedOut);
}

TEST_F(CCheckedCameraTest, shouldTurnTheClockSyncOnAndOffAgain)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    EXPECT_EQ(GetErrorKind(pCamera->SyncClock()), std::nullopt);
    EXPECT_TRUE(m_fake.IsClockSyncOn());
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_FALSE(m_fake.IsClockSyncOn());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=clock_sync from=false to=true by=program",
                                                 "[info] camera_value_changed camera=Front name=clock_sync from=true to=false by=program"));
}

TEST_F(CCheckedCameraTest, shouldLeaveAClockSyncOnThatWasOnBefore)
{
    m_fake.SetClockSync(true);
    const std::unique_ptr<CCheckedCamera> pCamera = Check();

    EXPECT_EQ(GetErrorKind(pCamera->SyncClock()), std::nullopt);
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_TRUE(m_fake.IsClockSyncOn());
    EXPECT_THAT(m_fake.GetCalls(), Not(Contains(StartsWith("WriteClockSync"))));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CCheckedCameraTest, shouldTellWhyTheClockSyncCannotBeTurnedOn)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});

    EXPECT_EQ(GetErrorKind(pCamera->SyncClock()), CameraErrorKind::Failed);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
    // There is nothing to turn off, which the camera would refuse as well.
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_THAT(m_fake.GetCalls(), Contains(StartsWith("WriteClockSync")).Times(1));
}

TEST_F(CCheckedCameraTest, shouldTurnOffAClockSyncThatTheCameraTurnedOnWithoutAnAnswer)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{SILENT});
    EXPECT_EQ(GetErrorKind(pCamera->SyncClock()), CameraErrorKind::TimedOut);
    m_fake.SetClockSync(true);
    m_fake.SetTaskResult(CameraTask::WriteClockSync, {});

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_FALSE(m_fake.IsClockSyncOn());
}

TEST_F(CCheckedCameraTest, shouldNameTheClockThatTheCameraFollows)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetClock("CLOCK1");
    EXPECT_EQ(pCamera->ReadClock(), std::nullopt);

    static_cast<void>(pCamera->SyncClock());
    EXPECT_EQ(pCamera->ReadClock(), "CLOCK1");
    m_fake.SetClock("CLOCK2");
    EXPECT_EQ(pCamera->ReadClock(), "CLOCK2");

    // The camera is still looking for one.
    m_fake.SetClock(std::nullopt);
    EXPECT_EQ(pCamera->ReadClock(), std::nullopt);
}

TEST_F(CCheckedCameraTest, shouldNameNoClockWhenTheCameraDoesNotTellIt)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->SyncClock());
    m_fake.SetClock("CLOCK1");

    for (const CameraError& error : {SILENT, REFUSED})
    {
        m_fake.SetTaskResult(CameraTask::ReadClock, std::unexpected{error});
        EXPECT_EQ(pCamera->ReadClock(), std::nullopt);
    }
}

TEST_F(CCheckedCameraTest, shouldCountLostImagesFromTheLastReset)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    ASSERT_TRUE(pCamera->Shoot(ShootingMode::Continuous));

    m_fake.SetLostFrameCount(5);
    EXPECT_EQ(pCamera->ReadLostCount(), 5);
    // Two more are lost before the reset, and they belong to the time before it.
    m_fake.SetLostFrameCount(7);
    pCamera->ResetLostCount(START);
    EXPECT_EQ(pCamera->ReadLostCount(), 0);
    ShowLoss(10, START + CCheckedCamera::LATE_LOSS_TIME);
    EXPECT_EQ(pCamera->ReadLostCount(), 3);
}

TEST_F(CCheckedCameraTest, shouldNotCountImagesThatShowAsLostWithinTwoSecondsAfterAReset)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    ASSERT_TRUE(pCamera->Shoot(ShootingMode::Continuous));
    m_fake.SetLostFrameCount(7);
    pCamera->ResetLostCount(START);

    ShowLoss(8, START + milliseconds{400});
    EXPECT_EQ(pCamera->ReadLostCount(), 0);
    ShowLoss(10, START + milliseconds{1999});
    EXPECT_EQ(pCamera->ReadLostCount(), 0);

    ShowLoss(11, START + milliseconds{2000});
    EXPECT_EQ(pCamera->ReadLostCount(), 1);
}

TEST_F(CCheckedCameraTest, shouldKeepTheLastLostCountWhenItCannotBeRead)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetLostFrameCount(5);
    static_cast<void>(pCamera->ReadLostCount());

    m_fake.SetTaskResult(CameraTask::ReadLostFrameCount, std::unexpected{REFUSED});
    EXPECT_EQ(pCamera->ReadLostCount(), 5);
    pCamera->ResetLostCount(START);
    EXPECT_EQ(pCamera->ReadLostCount(), 0);
}

/** @brief A camera that adjusts its white balance from 24 and 94 since `START`, and that ends only when a test wants it. */
class CBalancingCameraTest : public CCheckedCameraTest
{
protected:
    void SetUp() override
    {
        m_fake.SetBalanceEnds(false);
        m_pCamera = Check();
        ASSERT_EQ(GetErrorKind(m_pCamera->StartBalance(START)), std::nullopt);
        m_callCount = m_fake.GetCalls().size();
        m_observedCount = m_settingsObserver.GetCalls().size();
    }

    /** @brief Let the camera find other values on its way. */
    void MoveBalance(double red, double blue)
    {
        m_fake.SetValue(CameraSetting::BalanceRed, {.value = red, .minimum = 0.0, .maximum = 255.0});
        m_fake.SetValue(CameraSetting::BalanceBlue, {.value = blue, .minimum = 0.0, .maximum = 255.0});
    }

    /** @brief Expect that the observer was told once since the start that the camera ended, with the values that it uses. */
    void ExpectEndTold(double red, double blue) const
    {
        EXPECT_EQ(m_pCamera->GetSettings().balance->red.value, red);
        EXPECT_EQ(m_pCamera->GetSettings().balance->blue.value, blue);
        const std::vector<SettingsChangedCall> calls = m_settingsObserver.GetCalls();
        ASSERT_THAT(calls, SizeIs(m_observedCount + 1));
        EXPECT_EQ(calls.back().settings, m_pCamera->GetSettings());
        EXPECT_FALSE(calls.back().bBalancing);
    }

    std::unique_ptr<CCheckedCamera> m_pCamera;
    size_t m_callCount = 0;     // Of the calls that the camera got until it started.
    size_t m_observedCount = 0; // Of the values that the observer got until then.
};

TEST_F(CBalancingCameraTest, shouldTellThatTheCameraStarted)
{
    EXPECT_EQ(m_fake.GetCalls().back(), "StartWhiteBalance");
    ASSERT_EQ(m_observedCount, 2);
    EXPECT_TRUE(m_settingsObserver.GetCalls().back().bBalancing);
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings, m_pCamera->GetSettings());
}

TEST_F(CBalancingCameraTest, shouldTellTheNewValuesOnceWhenTheCameraIsDone)
{
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Running);
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount));

    m_fake.SetBalanced(30.0, 90.0);
    m_fake.SetBalanceEnds(true);
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{2}), BalanceProgress::Done);
    ExpectEndTold(30.0, 90.0);
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{3}), BalanceProgress::Idle);
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount + 1));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=balance_red from=24 to=30 by=user",
                                                 "[info] camera_value_changed camera=Front name=balance_blue from=94 to=90 by=user"));
}

TEST_F(CBalancingCameraTest, shouldGiveUpOnceWhenTheCameraIsNotDoneAfterTwoMinutes)
{
    MoveBalance(27.0, 94.0);

    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT - milliseconds{1}), BalanceProgress::Running);
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    EXPECT_THAT(GetCallsAfter(m_callCount), Contains("StopWhiteBalance").Times(1));
    ExpectEndTold(27.0, 94.0);
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT + seconds{1}), BalanceProgress::Idle);
    // Blue did not change.
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=balance_red from=24 to=27 by=user"));
}

TEST_F(CBalancingCameraTest, shouldGiveUpOnACameraThatDoesNotAnswerOnlyAfterTwoMinutes)
{
    m_fake.SetResponding(false);

    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Running);
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    EXPECT_THAT(GetCallsAfter(m_callCount), ElementsAre("IsWhiteBalanceRunning", "IsWhiteBalanceRunning"));
    ExpectEndTold(24.0, 94.0);
}

TEST_F(CBalancingCameraTest, shouldKeepWhatTheCameraFoundWhenAPersonStopsIt)
{
    MoveBalance(24.0, 91.0);

    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), std::nullopt);
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
    ExpectEndTold(24.0, 91.0);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=balance_blue from=94 to=91 by=user"));
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Idle);

    // A person may press the button again before the window knows that it ended.
    const size_t callCount = m_fake.GetCalls().size();
    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), std::nullopt);
    EXPECT_THAT(GetCallsAfter(callCount), IsEmpty());
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount + 1));
}

TEST_F(CBalancingCameraTest, shouldGoOnWhenTheCameraDoesNotStopSoThatItCanBeToldAgain)
{
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{REFUSED});
    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), CameraErrorKind::Failed);
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Running);

    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, {});
    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), std::nullopt);
    ExpectEndTold(24.0, 94.0);
}

TEST_F(CBalancingCameraTest, shouldNotBeDoneBeforeTheNewValuesAreRead)
{
    m_fake.SetBalanced(30.0, 90.0);
    m_fake.SetBalanceEnds(true);
    m_fake.SetReadResult(CameraSetting::BalanceRed, std::unexpected{SILENT});
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Running);
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount));

    m_fake.SetReadResult(CameraSetting::BalanceRed, {});
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{2}), BalanceProgress::Done);
    ExpectEndTold(30.0, 90.0);
    EXPECT_THAT(m_logger.GetLines(), SizeIs(2));
}

TEST_F(CBalancingCameraTest, shouldNotWaitLongerThanTwoMinutesForTheNewValues)
{
    m_fake.SetBalanceEnds(true);
    m_fake.SetReadResult(CameraSetting::BalanceRed, std::unexpected{SILENT});

    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    // Nothing more after the first question without an answer.
    EXPECT_EQ(m_fake.GetCalls().back(), "Read BalanceRed");
    EXPECT_THAT(GetCallsAfter(m_callCount), Contains("Read BalanceRed").Times(1));
    ExpectEndTold(24.0, 94.0);
}

TEST_F(CBalancingCameraTest, shouldTellTheValuesOfAStoppedCameraOnceTheyAreRead)
{
    MoveBalance(27.0, 92.0);
    m_fake.SetReadResult(CameraSetting::BalanceRed, std::unexpected{REFUSED});
    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), CameraErrorKind::Failed);
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount));

    m_fake.SetReadResult(CameraSetting::BalanceRed, {});
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Done);
    ExpectEndTold(27.0, 92.0);
}

TEST_F(CBalancingCameraTest, shouldStillStopACameraThatRefusedToStopInTime)
{
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{REFUSED});
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, {});
    m_callCount = m_fake.GetCalls().size();
    MoveBalance(29.0, 94.0);

    EXPECT_EQ(GetErrorKind(m_pCamera->Shoot(ShootingMode::OnRequest)), std::nullopt);
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings.balance->red.value, 29.0);
    EXPECT_THAT(m_logger.GetLines(), Contains("[info] camera_value_changed camera=Front name=balance_red from=24 to=29 by=user"));

    // It is known to have stopped now.
    m_callCount = m_fake.GetCalls().size();
    EXPECT_EQ(GetErrorKind(m_pCamera->StopBalance()), std::nullopt);
    EXPECT_THAT(GetCallsAfter(m_callCount), IsEmpty());
}

TEST_F(CBalancingCameraTest, shouldStillStopACameraThatDidNotAnswerInTime)
{
    m_fake.SetResponding(false);
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    m_fake.SetResponding(true);
    m_callCount = m_fake.GetCalls().size();

    EXPECT_TRUE(m_pCamera->Restore());
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
}

TEST_F(CCheckedCameraTest, shouldStopACameraThatStartedWithoutAnAnswer)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetTaskResult(CameraTask::StartWhiteBalance, std::unexpected{SILENT});
    EXPECT_EQ(GetErrorKind(pCamera->StartBalance(START)), CameraErrorKind::TimedOut);
    EXPECT_FALSE(m_settingsObserver.GetCalls().back().bBalancing);
    const size_t callCount = m_fake.GetCalls().size();

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(GetFirstCallAfter(callCount), "StopWhiteBalance");
}

TEST_F(CBalancingCameraTest, shouldStopACameraThatKeptItsPowerBeforeItGetsItsValuesAgain)
{
    m_pCamera->Detach().reset();
    std::unique_ptr<ILiveCamera> pConnection = Connect();
    m_callCount = m_fake.GetCalls().size();

    // While it adjusts the white balance, a real camera refuses values for it.
    EXPECT_THAT(m_pCamera->Reattach(std::move(pConnection)).settings, IsEmpty());
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
    EXPECT_THAT(GetCallsAfter(m_callCount), Contains("Write BalanceRed 24"));
}

TEST_F(CBalancingCameraTest, shouldNotStartAgainWhileTheCameraIsStillAtIt)
{
    MoveBalance(27.0, 92.0);

    // A person may press the button twice before the window knows that it started.
    EXPECT_EQ(GetErrorKind(m_pCamera->StartBalance(START + seconds{60})), std::nullopt);
    EXPECT_THAT(GetCallsAfter(m_callCount), IsEmpty());
    EXPECT_EQ(m_pCamera->PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
}

TEST_F(CBalancingCameraTest, shouldTellThatItGoesOnWhileAnotherSettingChanges)
{
    MoveBalance(26.0, 93.0);

    static_cast<void>(m_pCamera->Change(CameraSetting::Gain, 6.0, ChangedBy::User));
    EXPECT_TRUE(m_settingsObserver.GetCalls().back().bBalancing);
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings.balance->red.value, 26.0);

    MoveBalance(28.0, 93.0);
    static_cast<void>(m_pCamera->StopBalance());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] camera_value_changed camera=Front name=gain_db from=0 to=6 by=user",
                                                 "[info] camera_value_changed camera=Front name=balance_red from=24 to=28 by=user",
                                                 "[info] camera_value_changed camera=Front name=balance_blue from=94 to=93 by=user"));
}

TEST_F(CBalancingCameraTest, shouldEndBeforeTheCameraShootsOnRequest)
{
    MoveBalance(27.0, 92.0);

    EXPECT_EQ(GetErrorKind(m_pCamera->Shoot(ShootingMode::OnRequest)), std::nullopt);
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
    EXPECT_THAT(GetCallsAfter(m_callCount), Contains("Shoot OnRequest"));
    ExpectEndTold(27.0, 92.0);
}

TEST_F(CBalancingCameraTest, shouldGoOnWhileTheCameraShootsOnSignal)
{
    EXPECT_EQ(GetErrorKind(m_pCamera->Shoot(ShootingMode::OnSignal)), std::nullopt);
    EXPECT_EQ(GetErrorKind(m_pCamera->Shoot(ShootingMode::Continuous)), std::nullopt);
    EXPECT_THAT(GetCallsAfter(m_callCount), Not(Contains("StopWhiteBalance")));
    EXPECT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount));
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Running);
}

TEST_F(CBalancingCameraTest, shouldNotShootOnRequestWhenTheCameraDoesNotStop)
{
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{SILENT});

    EXPECT_EQ(GetErrorKind(m_pCamera->Shoot(ShootingMode::OnRequest)), CameraErrorKind::TimedOut);
    EXPECT_THAT(GetCallsAfter(m_callCount), ElementsAre("StopWhiteBalance"));
}

TEST_F(CBalancingCameraTest, shouldEndWithTheConnection)
{
    std::unique_ptr<ILiveCamera> pLost = m_pCamera->Detach();
    ExpectEndTold(24.0, 94.0);
    EXPECT_THAT(GetCallsAfter(m_callCount), IsEmpty());

    pLost.reset();
    static_cast<void>(m_pCamera->Reattach(Connect()));
    EXPECT_EQ(m_pCamera->PollBalance(START + seconds{1}), BalanceProgress::Idle);
}

TEST_F(CCheckedCameraTest, shouldTellThatTheWhiteBalanceDidNotStart)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetTaskResult(CameraTask::StartWhiteBalance, std::unexpected{REFUSED});

    EXPECT_EQ(GetErrorKind(pCamera->StartBalance(START)), CameraErrorKind::Failed);
    ASSERT_THAT(m_settingsObserver.GetCalls(), SizeIs(2));
    EXPECT_FALSE(m_settingsObserver.GetCalls()[1].bBalancing);
    EXPECT_EQ(pCamera->PollBalance(START), BalanceProgress::Idle);
}

TEST_F(CCheckedCameraTest, shouldGiveBackWhatTheProgramChangedAndKeepWhatAPersonChanged)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    static_cast<void>(pCamera->Change(CameraSetting::Exposure, 9.5, ChangedBy::User));
    static_cast<void>(pCamera->Change(CameraSetting::Gain, 6.0, ChangedBy::User));
    static_cast<void>(pCamera->Change(CameraSetting::BalanceRed, 30.0, ChangedBy::User));
    const size_t lineCount = m_logger.GetLines().size();

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting(), FIRST_SHOOTING);
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
    EXPECT_EQ(m_fake.GetValue(CameraSetting::Exposure).value, 9.5);
    EXPECT_EQ(m_fake.GetValue(CameraSetting::Gain).value, 6.0);
    EXPECT_EQ(m_fake.GetValue(CameraSetting::BalanceRed).value, 30.0);
    const std::vector<std::string> lines = m_logger.GetLines();
    EXPECT_THAT(std::vector<std::string>(lines.begin() + static_cast<std::ptrdiff_t>(lineCount), lines.end()),
                ElementsAre("[info] camera_value_changed camera=Front name=shooting_mode from=\"Off Line0\" to=\"On Line0\" by=program",
                            "[info] camera_value_changed camera=Front name=frames_per_second from=3 to=20 by=program"));
}

TEST_F(CCheckedCameraTest, shouldGiveBackTheKeysOfASignalAfterTheCameraShotOnSignal)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::OnSignal));
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    ASSERT_NE(m_fake.GetSignalDeviceKey(), 0);

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting(), FIRST_SHOOTING);
    EXPECT_EQ(m_fake.GetSignalDeviceKey(), 0);
}

TEST_F(CCheckedCameraTest, shouldNotTouchTheKeysOfACameraThatNeverShotOnSignal)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    static_cast<void>(pCamera->Shoot(ShootingMode::OnRequest));

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetCalls().back(), "RestoreShooting On Line0");
}

TEST_F(CCheckedCameraTest, shouldGiveBackTheKeysAlsoWhenTheCameraDidNotShootOnSignal)
{
    for (const CameraError& error : {SILENT, REFUSED})
    {
        const std::unique_ptr<CCheckedCamera> pCamera = Check();
        m_fake.SetTaskResult(CameraTask::Shoot, std::unexpected{error});
        EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::OnSignal)), error.kind);
        m_fake.SetTaskResult(CameraTask::Shoot, {});

        // It may have taken some of the keys before.
        EXPECT_TRUE(pCamera->Restore());
        EXPECT_EQ(m_fake.GetCalls().back(), "RestoreShooting On Line0 with keys");
    }
}

TEST_F(CCheckedCameraTest, shouldKeepAFrameRateThatAPersonChanged)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 5.0, ChangedBy::User));

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 5.0);
}

TEST_F(CCheckedCameraTest, shouldGiveBackTheFrameRateWhenTheCameraRefusedThatOfAPerson)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    ASSERT_EQ(GetErrorKind(pCamera->Change(CameraSetting::FrameRate, 1000.0, ChangedBy::User)), CameraErrorKind::Failed);

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
}

TEST_F(CCheckedCameraTest, shouldNotTouchAFrameRateThatOnlyFollowedTheExposureTime)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double exposureMs) { return SettingValue{.value = 1000.0 / exposureMs, .minimum = 0.06, .maximum = 1000.0 / exposureMs}; });
    static_cast<void>(pCamera->Change(CameraSetting::Exposure, 500.0, ChangedBy::User));

    // The camera would refuse its 20 images per second now.
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 2.0);
}

TEST_F(CCheckedCameraTest, shouldGiveBackAsMuchOfTheFrameRateAsALongExposureTimeAllows)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    m_fake.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double exposureMs) { return SettingValue{.value = 3.0, .minimum = 0.06, .maximum = 1000.0 / exposureMs}; });
    static_cast<void>(pCamera->Change(CameraSetting::Exposure, 100.0, ChangedBy::User));

    // Without the program the camera would have lowered its 20 images per second to 10 on its own.
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 10.0);
}

TEST_F(CCheckedCameraTest, shouldGiveBackAFrameRateThatTheCameraTookWithoutAnAnswer)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    m_fake.SetWriteResult(CameraSetting::FrameRate, std::unexpected{SILENT});
    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program)), CameraErrorKind::TimedOut);
    m_fake.SetValue(CameraSetting::FrameRate, {.value = 3.0, .minimum = 0.06, .maximum = 20.0});
    m_fake.SetWriteResult(CameraSetting::FrameRate, {});

    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
}

TEST_F(CCheckedCameraTest, shouldGiveBackTheRestWhenTheCameraRefusesOneOfThem)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    const auto setUp = [&pCamera] {
        EXPECT_TRUE(pCamera->SyncClock().has_value());
        EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous).has_value());
        EXPECT_TRUE(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program).has_value());
    };

    setUp();
    m_fake.SetTaskResult(CameraTask::RestoreShooting, std::unexpected{REFUSED});
    EXPECT_FALSE(pCamera->Restore());
    EXPECT_FALSE(m_fake.IsClockSyncOn());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
    m_fake.SetTaskResult(CameraTask::RestoreShooting, {});

    setUp();
    m_fake.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});
    EXPECT_FALSE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting().sMode, "On");
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
    m_fake.SetTaskResult(CameraTask::WriteClockSync, {});

    setUp();
    m_fake.SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});
    EXPECT_FALSE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting().sMode, "On");
    EXPECT_FALSE(m_fake.IsClockSyncOn());
}

TEST_F(CCheckedCameraTest, shouldGiveNothingMoreToACameraThatStopsAnswering)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->SyncClock());
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    static_cast<void>(pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));

    size_t callCount = m_fake.GetCalls().size();
    m_fake.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{SILENT});
    EXPECT_FALSE(pCamera->Restore());
    EXPECT_THAT(GetCallsAfter(callCount), ElementsAre("RestoreShooting On Line0", "WriteClockSync false"));

    callCount = m_fake.GetCalls().size();
    m_fake.SetTaskResult(CameraTask::RestoreShooting, std::unexpected{SILENT});
    EXPECT_FALSE(pCamera->Restore());
    EXPECT_THAT(GetCallsAfter(callCount), ElementsAre("RestoreShooting On Line0"));
}

TEST_F(CBalancingCameraTest, shouldEndBeforeTheCameraGetsItsValuesBack)
{
    static_cast<void>(m_pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
    m_observedCount = m_settingsObserver.GetCalls().size();
    m_callCount = m_fake.GetCalls().size();
    MoveBalance(27.0, 92.0);

    EXPECT_TRUE(m_pCamera->Restore());
    EXPECT_EQ(GetFirstCallAfter(m_callCount), "StopWhiteBalance");
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
    EXPECT_EQ(m_pCamera->GetSettings().balance->red.value, 27.0);
    ASSERT_THAT(m_settingsObserver.GetCalls(), SizeIs(m_observedCount + 1));
    EXPECT_FALSE(m_settingsObserver.GetCalls().back().bBalancing);
}

TEST_F(CBalancingCameraTest, shouldEndAlsoWhenTheCameraIsGivenUpWithoutAnAnswer)
{
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{SILENT});

    EXPECT_FALSE(m_pCamera->Restore());
    EXPECT_THAT(GetCallsAfter(m_callCount), ElementsAre("StopWhiteBalance"));
    ExpectEndTold(24.0, 94.0);
}

TEST_F(CBalancingCameraTest, shouldGiveBackTheRestWhenTheCameraDoesNotStop)
{
    static_cast<void>(m_pCamera->Shoot(ShootingMode::Continuous));
    m_fake.SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{REFUSED});

    EXPECT_FALSE(m_pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting().sMode, "On");
    ExpectEndTold(24.0, 94.0);
}

/** @brief A camera that a person set up and that then lost its connection. */
class CLostCameraTest : public CCheckedCameraTest
{
protected:
    void SetUp() override
    {
        m_pCamera = Check();
        static_cast<void>(m_pCamera->SyncClock());
        static_cast<void>(m_pCamera->Shoot(ShootingMode::Continuous));
        static_cast<void>(m_pCamera->Change(CameraSetting::FrameRate, 3.0, ChangedBy::Program));
        static_cast<void>(m_pCamera->Change(CameraSetting::Exposure, 9.5, ChangedBy::User));
        static_cast<void>(m_pCamera->Change(CameraSetting::Gain, 6.0, ChangedBy::User));
        static_cast<void>(m_pCamera->Change(CameraSetting::BalanceRed, 30.0, ChangedBy::User));
        static_cast<void>(m_pCamera->Change(CameraSetting::BalanceBlue, 80.0, ChangedBy::User));
        m_before = m_pCamera->GetSettings();
        m_pCamera->Detach().reset();
        m_lineCount = m_logger.GetLines().size();
    }

    /** @brief Let the camera start with the values that it keeps without power, as after its cable was out. */
    void Restart()
    {
        m_fake.SetShooting({.sMode = "On", .sSignalSource = "Line2", .signalGroupKey = FIRST_SHOOTING.signalGroupKey, .signalGroupMask = FIRST_SHOOTING.signalGroupMask});
        m_fake.SetClockSync(false);
        m_fake.SetValue(CameraSetting::Exposure, {.value = 50.0, .minimum = 0.01, .maximum = 16'000.0});
        m_fake.SetValue(CameraSetting::Gain, {.value = 1.0, .minimum = 0.0, .maximum = 20.8});
        m_fake.SetValue(CameraSetting::FrameRate, {.value = 15.0, .minimum = 0.06, .maximum = 20.0});
        m_fake.SetValue(CameraSetting::BalanceRed, {.value = 11.0, .minimum = 0.0, .maximum = 255.0});
        m_fake.SetValue(CameraSetting::BalanceBlue, {.value = 12.0, .minimum = 0.0, .maximum = 255.0});
    }

    /** @brief Expect that the camera uses the values from before the loss. */
    void ExpectSentAgain() const
    {
        EXPECT_EQ(m_fake.GetValue(CameraSetting::Exposure).value, 9.5);
        EXPECT_EQ(m_fake.GetValue(CameraSetting::Gain).value, 6.0);
        EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 3.0);
        EXPECT_EQ(m_fake.GetValue(CameraSetting::BalanceRed).value, 30.0);
        EXPECT_EQ(m_fake.GetValue(CameraSetting::BalanceBlue).value, 80.0);
        EXPECT_EQ(m_pCamera->GetSettings(), m_before);
        EXPECT_TRUE(m_fake.IsClockSyncOn());
    }

    /** @brief Connect again, and expect that the camera matches its clock again or not, whatever else it takes. */
    void ExpectClockSyncSentAgain(bool bSentAgain)
    {
        EXPECT_EQ(m_pCamera->Reattach(Connect()).bClockSync, !bSentAgain);
        EXPECT_EQ(m_fake.IsClockSyncOn(), bSentAgain);
    }

    std::unique_ptr<CCheckedCamera> m_pCamera;
    CameraSettings m_before; // The values at the loss.
    size_t m_lineCount = 0;  // Of the log until the loss.
};

TEST_F(CLostCameraTest, shouldKeepTheValuesFromBeforeTheLoss)
{
    EXPECT_FALSE(m_fake.IsConnected());
    EXPECT_EQ(m_pCamera->GetFormat(), COLOR_FORMAT);
    EXPECT_EQ(m_pCamera->GetSettings().exposure.value, 9.5);
    EXPECT_EQ(m_pCamera->GetSettings().balance.value().blue.value, 80.0);
}

TEST_F(CLostCameraTest, shouldNotBeAbleToGiveValuesBack)
{
    const size_t callCount = m_fake.GetCalls().size();

    EXPECT_FALSE(m_pCamera->Restore());
    EXPECT_THAT(GetCallsAfter(callCount), IsEmpty());
}

TEST_F(CLostCameraTest, shouldSendTheValuesAgainAndGoOnWithTheImages)
{
    Restart();
    const size_t observedCount = m_settingsObserver.GetCalls().size();

    const NotResent notResent = m_pCamera->Reattach(Connect());
    EXPECT_THAT(notResent.settings, IsEmpty());
    EXPECT_FALSE(notResent.bClockSync);
    EXPECT_EQ(notResent.used, m_before);
    ExpectSentAgain();
    EXPECT_EQ(m_fake.GetShooting().sMode, "Off");
    EXPECT_TRUE(m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START}));
    EXPECT_EQ(m_pCamera->GetFeed().GetLastArrival(), START);
    ASSERT_THAT(m_settingsObserver.GetCalls(), SizeIs(observedCount + 1));
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings, m_before);
}

TEST_F(CLostCameraTest, shouldLogWhatTheCameraHadWhenItCameBack)
{
    Restart();

    static_cast<void>(m_pCamera->Reattach(Connect()));
    const std::vector<std::string> lines = m_logger.GetLines();
    EXPECT_THAT(std::vector<std::string>(lines.begin() + static_cast<std::ptrdiff_t>(m_lineCount), lines.end()),
                ElementsAre("[info] camera_value_changed camera=Front name=exposure_ms from=50 to=9.5 by=program",
                            "[info] camera_value_changed camera=Front name=gain_db from=1 to=6 by=program",
                            "[info] camera_value_changed camera=Front name=frames_per_second from=15 to=3 by=program",
                            "[info] camera_value_changed camera=Front name=balance_red from=11 to=30 by=program",
                            "[info] camera_value_changed camera=Front name=balance_blue from=12 to=80 by=program",
                            "[info] camera_value_changed camera=Front name=clock_sync from=false to=true by=program",
                            "[info] camera_value_changed camera=Front name=shooting_mode from=\"On Line2\" to=\"Off Line2\" by=program"));
}

TEST_F(CLostCameraTest, shouldSendTheExposureTimeBeforeTheFrameRateThatItAllows)
{
    m_fake.SetValue(CameraSetting::Exposure, {.value = 500.0, .minimum = 0.01, .maximum = 16'000.0});
    m_fake.SetValue(CameraSetting::FrameRate, {.value = 2.0, .minimum = 0.06, .maximum = 2.0});
    m_fake.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double) { return SettingValue{.value = 15.0, .minimum = 0.06, .maximum = 20.0}; });

    EXPECT_THAT(m_pCamera->Reattach(Connect()).settings, IsEmpty());
    ExpectSentAgain();
}

TEST_F(CLostCameraTest, shouldTellWhichSettingsTheCameraDoesNotTakeAgain)
{
    Restart();
    m_fake.SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    m_fake.SetWriteResult(CameraSetting::BalanceRed, std::unexpected{REFUSED});

    const NotResent notResent = m_pCamera->Reattach(Connect());
    EXPECT_THAT(notResent.settings, ElementsAre(CameraSetting::Gain, CameraSetting::BalanceRed));
    EXPECT_FALSE(notResent.bClockSync);
    EXPECT_EQ(notResent.used, m_pCamera->GetSettings());
    EXPECT_EQ(m_pCamera->GetSettings().gain.value, 1.0);
    EXPECT_EQ(m_pCamera->GetSettings().balance->red.value, 11.0);
    EXPECT_EQ(m_pCamera->GetSettings().exposure.value, 9.5);
    EXPECT_EQ(m_fake.GetShooting().sMode, "Off");
}

TEST_F(CLostCameraTest, shouldSendTheSameValuesNextTimeWhenTheCameraStopsAnswering)
{
    Restart();
    m_fake.SetWriteResult(CameraSetting::Gain, std::unexpected{SILENT});

    const NotResent notResent = m_pCamera->Reattach(Connect());
    EXPECT_THAT(notResent.settings, ElementsAre(CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue));
    EXPECT_TRUE(notResent.bClockSync);
    // A person gets to know what the camera really uses now.
    EXPECT_EQ(notResent.used.gain.value, 1.0);
    EXPECT_EQ(m_fake.GetCalls().back(), "Write Gain 6");
    EXPECT_EQ(m_pCamera->GetSettings(), m_before);
    EXPECT_EQ(m_settingsObserver.GetCalls().back().settings, m_before);

    m_pCamera->Detach().reset();
    m_fake.SetWriteResult(CameraSetting::Gain, {});
    EXPECT_THAT(m_pCamera->Reattach(Connect()).settings, IsEmpty());
    ExpectSentAgain();
}

TEST_F(CLostCameraTest, shouldNotTurnTheClockSyncOnTwiceInACameraThatKeptItsPower)
{
    const size_t callCount = m_fake.GetCalls().size();

    ExpectClockSyncSentAgain(true);
    EXPECT_THAT(GetCallsAfter(callCount), Not(Contains(StartsWith("WriteClockSync"))));
    EXPECT_TRUE(m_pCamera->Restore());
    EXPECT_FALSE(m_fake.IsClockSyncOn());
}

TEST_F(CLostCameraTest, shouldTellThatTheCameraDoesNotMatchItsClockAgain)
{
    Restart();
    for (const CameraTask task : {CameraTask::ReadClockSync, CameraTask::WriteClockSync})
    {
        m_fake.SetTaskResult(task, std::unexpected{REFUSED});
        ExpectClockSyncSentAgain(false);
        // Everything else works as before.
        EXPECT_EQ(m_pCamera->GetSettings(), m_before);
        EXPECT_EQ(m_fake.GetCalls().back(), "Read BalanceBlue");
        EXPECT_TRUE(m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START}));
        m_fake.SetTaskResult(task, {});
        m_pCamera->Detach().reset();
    }

    ExpectClockSyncSentAgain(true);
}

TEST_F(CLostCameraTest, shouldSendNothingMoreWhenTheCameraDoesNotAnswerAboutItsClock)
{
    Restart();
    m_fake.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{SILENT});

    ExpectClockSyncSentAgain(false);
    EXPECT_EQ(m_fake.GetCalls().back(), "WriteClockSync true");
}

TEST_F(CCheckedCameraTest, shouldLeaveAClockSyncOnThatWasOnBeforeAlsoAfterALoss)
{
    m_fake.SetClockSync(true);
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    pCamera->Detach().reset();
    m_fake.SetClockSync(false);

    EXPECT_FALSE(pCamera->Reattach(Connect()).bClockSync);
    EXPECT_TRUE(m_fake.IsClockSyncOn());
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_TRUE(m_fake.IsClockSyncOn());
}

TEST_F(CLostCameraTest, shouldSendNothingToACameraThatDoesNotAnswerAtAll)
{
    std::unique_ptr<ILiveCamera> pConnection = Connect();
    const size_t callCount = m_fake.GetCalls().size();
    m_fake.SetResponding(false);

    const NotResent notResent = m_pCamera->Reattach(std::move(pConnection));
    EXPECT_THAT(notResent.settings, SizeIs(5));
    EXPECT_TRUE(notResent.bClockSync);
    EXPECT_THAT(GetCallsAfter(callCount), ElementsAre("ReadShooting"));
}

TEST_F(CLostCameraTest, shouldGiveBackTheValuesFromBeforeTheFirstConnection)
{
    Restart();
    static_cast<void>(m_pCamera->Reattach(Connect()));

    EXPECT_TRUE(m_pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting(), FIRST_SHOOTING);
    EXPECT_FALSE(m_fake.IsClockSyncOn());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 20.0);
    EXPECT_EQ(m_fake.GetValue(CameraSetting::Exposure).value, 9.5);
}

TEST_F(CCheckedCameraTest, shouldGiveBackTheKeysFromBeforeTheFirstConnectionAlsoAfterALoss)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::OnSignal));
    pCamera->Detach().reset();

    // The camera kept its power, so it still has the keys of the program when it is read again.
    static_cast<void>(pCamera->Reattach(Connect()));
    ASSERT_NE(m_fake.GetShooting().signalGroupKey, FIRST_SHOOTING.signalGroupKey);
    EXPECT_TRUE(pCamera->Restore());
    EXPECT_EQ(m_fake.GetShooting(), FIRST_SHOOTING);
    EXPECT_EQ(m_fake.GetSignalDeviceKey(), 0);
}

TEST_F(CLostCameraTest, shouldKeepAFrameRateThatAPersonChangedBeforeTheLoss)
{
    static_cast<void>(m_pCamera->Reattach(Connect()));
    static_cast<void>(m_pCamera->Change(CameraSetting::FrameRate, 5.0, ChangedBy::User));
    m_pCamera->Detach().reset();
    Restart();
    static_cast<void>(m_pCamera->Reattach(Connect()));

    EXPECT_TRUE(m_pCamera->Restore());
    EXPECT_EQ(m_fake.GetValue(CameraSetting::FrameRate).value, 5.0);
}

TEST_F(CLostCameraTest, shouldTellTheFormatThatTheCameraCameBackWith)
{
    CameraFormat smaller = COLOR_FORMAT;
    smaller.iHeight = 1024;
    smaller.bytesPerFrame = COLOR_FORMAT.bytesPerFrame / 2;
    m_fake.SetFormat(smaller);

    static_cast<void>(m_pCamera->Reattach(Connect()));
    EXPECT_EQ(m_pCamera->GetFormat(), smaller);
}

TEST_F(CCheckedCameraTest, shouldCountLostImagesFromZeroAfterAReconnection)
{
    const std::unique_ptr<CCheckedCamera> pCamera = Check();
    ASSERT_TRUE(pCamera->Shoot(ShootingMode::Continuous));
    m_fake.SetLostFrameCount(7);
    pCamera->ResetLostCount(START);
    ShowLoss(9, START + CCheckedCamera::LATE_LOSS_TIME);
    ASSERT_EQ(pCamera->ReadLostCount(), 2);
    pCamera->Detach().reset();

    static_cast<void>(pCamera->Reattach(Connect()));
    EXPECT_EQ(pCamera->ReadLostCount(), 0);
    m_fake.SetLostFrameCount(4);
    EXPECT_EQ(pCamera->ReadLostCount(), 4);
}

TEST_F(CCheckedCameraTest, shouldDropImagesOfALostConnectionThatOutlivesIt)
{
    std::unique_ptr<CCheckedCamera> pCamera = Check();
    static_cast<void>(pCamera->Shoot(ShootingMode::Continuous));
    const std::unique_ptr<ILiveCamera> pLost = pCamera->Detach();
    pCamera.reset();

    // The camera answers again, but too late.
    EXPECT_TRUE(m_fake.SendFrame({.image = cv::Mat(2, 3, CV_8UC3), .receivedAt = START}));
    EXPECT_EQ(m_frameObserver.GetCount("SERIAL1"), 0);
}

TEST_F(CCheckedCameraTest, shouldBeUsedWhileTheCameraSendsImagesFromAnotherThread)
{
    std::unique_ptr<CCheckedCamera> pCamera = Check();
    ASSERT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), std::nullopt);
    std::jthread cameraThread{[this](const std::stop_token& stopToken) {
        const cv::Mat image(2, 3, CV_8UC3, cv::Scalar::all(7));
        while (!stopToken.stop_requested())
        {
            m_fake.SendFrame({.image = image, .receivedAt = steady_clock::now()});
            std::this_thread::sleep_for(milliseconds{1});
        }
    }};
    const auto hasImageAfter = [&pCamera](uint64_t number) { return WaitUntil([&] { return pCamera->GetFeed().GetLatest().number > number; }); };

    ASSERT_TRUE(hasImageAfter(0));
    EXPECT_EQ(GetErrorKind(pCamera->Change(CameraSetting::Gain, 6.0, ChangedBy::User)), std::nullopt);
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::OnRequest)), std::nullopt);
    const uint64_t numberOnRequest = pCamera->GetFeed().GetLatest().number;
    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), std::nullopt);
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), std::nullopt);
    EXPECT_EQ(pCamera->GetFeed().GetLatest().number, numberOnRequest);
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous)), std::nullopt);
    ASSERT_TRUE(hasImageAfter(numberOnRequest));

    pCamera->Detach().reset();
    EXPECT_THAT(pCamera->Reattach(Connect()).settings, IsEmpty());
    ASSERT_TRUE(hasImageAfter(pCamera->GetFeed().GetLatest().number));
    // The lost connection still brings images while this object goes away.
    const std::unique_ptr<ILiveCamera> pLost = pCamera->Detach();
    pCamera.reset();
}
