#include "CameraTuning.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraPreset.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeClock.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakePresetRepository.h"
#include "LocalTime.h"
#include "PresetShelf.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::_;
using testing::Contains;
using testing::ElementsAre;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::Not;
using testing::Optional;
using testing::StartsWith;
using testing::UnorderedElementsAre;
using testing::VariantWith;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};
static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 11, .iUtcOffsetMinutes = 540};
static constexpr uint64_t LOST_COUNT = 7;
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused"};

static const std::string COLOR = "SERIAL3"; // 5MP_1, a MODEL-5C
static const std::string GREY = "SERIAL1";  // 1MP_1, a MODEL-1M

/** @brief Get the values of a preset for the model of `COLOR` that the camera takes. */
static PresetData GetNut()
{
    return {.sModel = "MODEL-5C", .sName = "metal nut", .exposureMs = 9.5, .gainDb = 6.0, .iFramesPerSecond = 3, .balance = PresetBalance{.red = 30.0, .blue = 80.0}, .savedAt = NOW};
}

/** @brief Let the largest frame rate of a camera follow its exposure time, and its frame rate where that would be above it. */
static void LimitFrameRate(CFakeLiveCamera& camera)
{
    camera.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [before = camera.GetValue(CameraSetting::FrameRate)](double exposureMs) {
        const double maximum = std::min(before.maximum, 999.8 / exposureMs);
        return SettingValue{.value = std::min(before.value, maximum), .minimum = before.minimum, .maximum = maximum};
    });
}

class CCameraTuningTest : public testing::Test
{
protected:
    CCameraTuningTest()
    {
        m_connected.Connect(GREY, START);
        m_connected.Connect(COLOR, START);
    }

    /** @brief Start with one preset in the file. */
    void LoadFile(const PresetData& data)
    {
        m_repository.SetLoadResult(std::vector{CCameraPreset::Create(data).value()});
        static_cast<void>(m_tuning.StartUp());
    }

    /** @brief Get the values that a camera was sent, in their order. */
    [[nodiscard]] std::vector<std::string> GetWrites(const std::string& sSerialNumber)
    {
        std::vector<std::string> writes;
        std::ranges::copy_if(m_connected.GetCamera(sSerialNumber).GetCalls(), std::back_inserter(writes), [](const std::string& sCall) { return sCall.starts_with("Write "); });
        return writes;
    }

    [[nodiscard]] CameraDescriptor GetCamera(const std::string& sSerialNumber)
    {
        return m_connected.GetCamera(sSerialNumber).GetCamera();
    }

    /** @brief Let images of `COLOR` get lost and tell a person about them. */
    void LoseImages()
    {
        m_connected.GetCamera(COLOR).SetLostFrameCount(LOST_COUNT);
        m_notices.Show(ImagesNotReceived{.camera = GetCamera(COLOR), .lostCount = LOST_COUNT}, "gaps");
    }

    [[nodiscard]] uint64_t ReadLostCount(const std::string& sSerialNumber)
    {
        uint64_t count = 0;
        EXPECT_TRUE(m_connected.GetRoster().Use(sSerialNumber, [&count](CCheckedCamera& camera) { count = camera.ReadLostCount(); }));
        return count;
    }

    /** @brief Tell whether a camera was adjusting its white balance when a person was told about its settings last. */
    [[nodiscard]] bool IsBalancing() const
    {
        return m_connected.GetSettingsObserver().GetCalls().back().bBalancing;
    }

    CConnectedRoster m_connected;
    CFakePresetRepository m_repository;
    CPresetShelf m_shelf{m_repository};
    CFakeLogger m_logger; // Without the lines of the cameras, which m_connected has.
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_logger};
    const CFakeClock m_clock{NOW};
    CCameraTuning m_tuning{m_connected.GetRoster(), m_shelf, m_notices, m_clock, m_logger};
};

TEST_F(CCameraTuningTest, shouldSendAValueForAPerson)
{
    m_tuning.Set(COLOR, CameraSetting::Exposure, 12.5, START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 12.5"));
    EXPECT_THAT(GetWrites(GREY), IsEmpty());
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains("[info] camera_value_changed camera=5MP_1 name=exposure_ms from=10 to=12.5 by=user"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldTellTheValueOnTheScreenWhenTheCameraRefusesAnother)
{
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);
    camera.SetValue(CameraSetting::FrameRate, {.value = 2.99994, .minimum = 0.06, .maximum = 21.95});
    camera.SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});

    m_tuning.Set(COLOR, CameraSetting::FrameRate, 5.0, START);

    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::FrameRate, 3.0))));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] camera_value_not_changed camera=5MP_1 name=frames_per_second used_value=3 cause=refused"));
}

TEST_F(CCameraTuningTest, shouldTellTheLastKnownValueWhenTheCameraDoesNotAnswer)
{
    m_connected.GetCamera(COLOR).SetResponding(false);

    m_tuning.Set(COLOR, CameraSetting::Gain, 5.0, START);

    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::Gain, 0.0))));
}

TEST_F(CCameraTuningTest, shouldAcceptOneImagePerSecondFromTheScreenWhenTheExposureTimeAllowsSlightlyLess)
{
    // The camera sends 0.9998 images per second now, which the screen shows as 1, and would refuse 1.
    LimitFrameRate(m_connected.GetCamera(COLOR));
    m_tuning.Set(COLOR, CameraSetting::Exposure, 1000.0, START);

    m_tuning.Set(COLOR, CameraSetting::FrameRate, 1.0, START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 1000"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldHalveTheFrameRateAndForgetTheLostImages)
{
    m_tuning.Set(COLOR, CameraSetting::FrameRate, 11.9996, START);
    LoseImages();

    m_tuning.HalveFrameRate(COLOR, START);

    EXPECT_EQ(m_connected.GetCamera(COLOR).GetValue(CameraSetting::FrameRate).value, 6.0);
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains("[info] camera_value_changed camera=5MP_1 name=frames_per_second from=11.9996 to=6 by=user"));
    EXPECT_EQ(ReadLostCount(COLOR), 0);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CCameraTuningTest, shouldForgetTheLostImagesAlsoWhenTheFrameRateCannotBeLower)
{
    // The camera would refuse one image per second during this exposure time.
    LimitFrameRate(m_connected.GetCamera(COLOR));
    m_tuning.Set(COLOR, CameraSetting::Exposure, 1000.0, START);
    LoseImages();

    m_tuning.HalveFrameRate(COLOR, START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 1000"));
    EXPECT_EQ(ReadLostCount(COLOR), 0);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CCameraTuningTest, shouldSendTheHalvedFrameRateAlsoWhenTheExposureTimeAlreadyLowersItThatFar)
{
    // Otherwise the camera would go back to the frame rate from before as soon as the exposure time is short again.
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);
    LimitFrameRate(camera);
    m_tuning.Set(COLOR, CameraSetting::Exposure, 714.0, START);
    ASSERT_NEAR(camera.GetValue(CameraSetting::FrameRate).value, 1.4, 0.01);

    m_tuning.HalveFrameRate(COLOR, START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 714", "Write FrameRate 1"));
}

TEST_F(CCameraTuningTest, shouldKeepTheNumberOfLostImagesWhenTheCameraKeepsItsFrameRate)
{
    LoseImages();
    m_connected.GetCamera(COLOR).SetWriteResult(CameraSetting::FrameRate, std::unexpected{REFUSED});

    m_tuning.HalveFrameRate(COLOR, START);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::FrameRate, 21.0))));
    m_tuning.Set(COLOR, CameraSetting::FrameRate, 3.0, START);

    EXPECT_EQ(ReadLostCount(COLOR), LOST_COUNT);
}

TEST_F(CCameraTuningTest, shouldForgetTheLostImagesWhenAPersonLowersTheFrameRate)
{
    LoseImages();

    m_tuning.Set(COLOR, CameraSetting::FrameRate, 5.0, START);

    EXPECT_EQ(ReadLostCount(COLOR), 0);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CCameraTuningTest, shouldKeepTheLostImagesWhenAPersonSendsTheSameFrameRateOrAHigherOne)
{
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);
    m_tuning.Set(COLOR, CameraSetting::FrameRate, 3.0, START - seconds{10});
    ASSERT_TRUE(camera.SendFrame({.image = cv::Mat(2, 2, CV_8UC3), .receivedAt = START}));
    // As a real camera does, which then uses less than before although nobody lowered it.
    camera.SetFollower(CameraSetting::FrameRate, CameraSetting::FrameRate, [](double frameRate) { return SettingValue{.value = frameRate * 0.99998, .minimum = 0.06, .maximum = 21.95}; });
    LoseImages();

    m_tuning.Set(COLOR, CameraSetting::FrameRate, 3.0, START);
    m_tuning.Set(COLOR, CameraSetting::FrameRate, 5.0, START);

    EXPECT_EQ(ReadLostCount(COLOR), LOST_COUNT);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<ImagesNotReceived>(_)));
}

TEST_F(CCameraTuningTest, shouldKeepTheLostImagesWhenOnlyALongerExposureTimeLowersTheFrameRate)
{
    LimitFrameRate(m_connected.GetCamera(COLOR));
    LoseImages();

    m_tuning.Set(COLOR, CameraSetting::Exposure, 500.0, START);

    EXPECT_EQ(ReadLostCount(COLOR), LOST_COUNT);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<ImagesNotReceived>(_)));
}

TEST_F(CCameraTuningTest, shouldForgetTheLostImagesWhenAPresetLowersTheFrameRate)
{
    // The exposure time alone lowers it, before the frame rate of the preset is looked at.
    PresetData slow = GetNut();
    slow.exposureMs = 1000.0;
    slow.iFramesPerSecond = 1;
    LoadFile(slow);
    LimitFrameRate(m_connected.GetCamera(COLOR));
    LoseImages();

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_EQ(ReadLostCount(COLOR), 0);
    EXPECT_EQ(m_noticeObserver.GetVisible(), std::nullopt);
}

TEST_F(CCameraTuningTest, shouldKeepTheLostImagesWhenAPresetRaisesTheFrameRate)
{
    // Its exposure time lets the camera go up to 21 images per second for a moment, before it gets the 12 of the preset.
    PresetData fast = GetNut();
    fast.iFramesPerSecond = 12;
    LoadFile(fast);
    LimitFrameRate(m_connected.GetCamera(COLOR));
    m_tuning.Set(COLOR, CameraSetting::Exposure, 500.0, START);
    LoseImages();

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_EQ(ReadLostCount(COLOR), LOST_COUNT);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<ImagesNotReceived>(_)));
}

TEST_F(CCameraTuningTest, shouldNotCountAnImageThatShowsAsLostOnlyWithTheNextOneOfACameraWithOneImagePerSecond)
{
    PresetData slow = GetNut();
    slow.iFramesPerSecond = 1;
    LoadFile(slow);
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);

    m_tuning.LoadPreset(COLOR, "metal nut", START);
    // The values take a moment to be sent and the next image comes a second after the lost one, which was sent just before the frame rate changed.
    camera.SetLostFrameCount(1);
    ASSERT_TRUE(camera.SendFrame({.image = cv::Mat(2, 2, CV_8UC3), .receivedAt = START + milliseconds{1300}}));

    EXPECT_EQ(ReadLostCount(COLOR), 0);
}

TEST_F(CCameraTuningTest, shouldNotCountImagesThatGotLostBeforeTheFrameRateWasLowered)
{
    LoadFile(GetNut());
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);
    uint64_t lostCount = 0;
    const auto loseOne = [&](steady_clock::time_point shownAt) {
        camera.SetLostFrameCount(++lostCount);
        ASSERT_TRUE(camera.SendFrame({.image = cv::Mat(2, 2, CV_8UC3), .receivedAt = shownAt}));
    };
    const auto expectCountedAnew = [&](steady_clock::time_point loweredAt) {
        loseOne(loweredAt + milliseconds{400});
        EXPECT_EQ(ReadLostCount(COLOR), 0);
        loseOne(loweredAt + CCheckedCamera::LATE_LOSS_TIME);
        EXPECT_EQ(ReadLostCount(COLOR), 1);
    };

    m_tuning.Set(COLOR, CameraSetting::FrameRate, 12.0, START + seconds{10});
    expectCountedAnew(START + seconds{10});
    m_tuning.HalveFrameRate(COLOR, START + seconds{20});
    expectCountedAnew(START + seconds{20});
    m_tuning.LoadPreset(COLOR, "metal nut", START + seconds{30});
    expectCountedAnew(START + seconds{30});
}

TEST_F(CCameraTuningTest, shouldStartTheWhiteBalanceWithoutWaitingForItsEnd)
{
    m_connected.GetCamera(COLOR).SetBalanceEnds(false);

    m_tuning.BalanceOnce(COLOR, START);

    EXPECT_EQ(m_connected.GetCamera(COLOR).GetCalls().back(), "StartWhiteBalance");
    EXPECT_TRUE(IsBalancing());
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    m_connected.GetRoster().Use(COLOR, [](CCheckedCamera& camera) {
        EXPECT_EQ(camera.PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT - seconds{1}), BalanceProgress::Running);
        EXPECT_EQ(camera.PollBalance(START + CCheckedCamera::BALANCE_TIMEOUT), BalanceProgress::TimedOut);
    });
}

TEST_F(CCameraTuningTest, shouldTellThatTheWhiteBalanceDidNotStart)
{
    m_connected.GetCamera(COLOR).SetTaskResult(CameraTask::StartWhiteBalance, std::unexpected{REFUSED});

    m_tuning.BalanceOnce(COLOR, START);

    EXPECT_FALSE(IsBalancing());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::BalanceRed, 24.0))));
}

TEST_F(CCameraTuningTest, shouldStopTheWhiteBalanceWithoutANotice)
{
    m_connected.GetCamera(COLOR).SetBalanceEnds(false);
    m_tuning.BalanceOnce(COLOR, START);

    m_tuning.StopBalance(COLOR);

    EXPECT_THAT(m_connected.GetCamera(COLOR).GetCalls(), Contains("StopWhiteBalance"));
    EXPECT_FALSE(IsBalancing());
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldLeaveTheWhiteBalanceRunningWithoutANoticeWhenTheCameraDoesNotStop)
{
    m_connected.GetCamera(COLOR).SetBalanceEnds(false);
    m_connected.GetCamera(COLOR).SetTaskResult(CameraTask::StopWhiteBalance, std::unexpected{REFUSED});
    m_tuning.BalanceOnce(COLOR, START);

    m_tuning.StopBalance(COLOR);

    EXPECT_TRUE(IsBalancing());
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldSaveWhatTheCameraUsesUnderTheNameOfItsModel)
{
    LoadFile(GetNut());
    m_tuning.Set(COLOR, CameraSetting::Exposure, 45.345, START);
    m_tuning.Set(COLOR, CameraSetting::FrameRate, 2.99994, START);

    const std::optional<std::vector<CCameraPreset>> presets = m_tuning.SavePreset(COLOR, " cable ");

    const CCameraPreset cable = CCameraPreset::Create({.sModel = "MODEL-5C", .sName = "cable", .exposureMs = 45.345, .gainDb = 0.0, .iFramesPerSecond = 3, .balance = PresetBalance{.red = 24.0, .blue = 94.0}, .savedAt = NOW}).value();
    EXPECT_THAT(presets, Optional(UnorderedElementsAre(CCameraPreset::Create(GetNut()).value(), cable)));
    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(*presets));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] preset_saved preset=cable camera=5MP_1"));
}

TEST_F(CCameraTuningTest, shouldSaveNoWhiteBalanceOfAGreyCamera)
{
    const std::optional<std::vector<CCameraPreset>> presets = m_tuning.SavePreset(GREY, "cable");

    ASSERT_TRUE(presets.has_value());
    EXPECT_EQ(presets->front().GetData().balance, std::nullopt);
}

TEST_F(CCameraTuningTest, shouldSaveOneImagePerSecondWhenALongExposureTimeAllowsLess)
{
    LimitFrameRate(m_connected.GetCamera(COLOR));
    m_tuning.Set(COLOR, CameraSetting::Exposure, 2000.0, START);

    const std::optional<std::vector<CCameraPreset>> presets = m_tuning.SavePreset(COLOR, "dark");

    ASSERT_TRUE(presets.has_value());
    EXPECT_EQ(presets->front().GetData().iFramesPerSecond, 1);
}

TEST_F(CCameraTuningTest, shouldOnlyLogThatAPresetIsNotSaved)
{
    m_repository.SetSaveResult(std::unexpected{"full"});

    EXPECT_EQ(m_tuning.SavePreset(COLOR, "cable"), std::nullopt);

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] preset_not_saved preset=cable camera=5MP_1 cause=full"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldNotSaveAPresetWithANameThatNoPresetMayHave)
{
    EXPECT_EQ(m_tuning.SavePreset(COLOR, "ca\x01"
                                         "ble"),
              std::nullopt);

    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] preset_not_saved preset=ca\x01"
                                                 "ble camera=5MP_1 cause=\"name is not valid\""));
}

TEST_F(CCameraTuningTest, shouldSendEveryValueOfAPreset)
{
    LoadFile(GetNut());

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 9.5", "Write Gain 6", "Write FrameRate 3", "Write BalanceRed 30", "Write BalanceBlue 80"));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains("[info] camera_value_changed camera=5MP_1 name=gain_db from=0 to=6 by=user"));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] preset_loaded preset=\"metal nut\" camera=5MP_1"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldLoadThePresetOfTheModelOfTheCamera)
{
    PresetData other = GetNut();
    other.sModel = "MODEL-1M";
    other.exposureMs = 20.0;
    m_repository.SetLoadResult(std::vector{CCameraPreset::Create(other).value(), CCameraPreset::Create(GetNut()).value()});
    static_cast<void>(m_tuning.StartUp());

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_EQ(m_connected.GetCamera(COLOR).GetValue(CameraSetting::Exposure).value, 9.5);
}

TEST_F(CCameraTuningTest, shouldSendAFrameRateThatOnlyTheExposureTimeOfThePresetAllows)
{
    PresetData fast = GetNut();
    fast.exposureMs = 10.0;
    fast.iFramesPerSecond = 12;
    LoadFile(fast);
    CFakeLiveCamera& camera = m_connected.GetCamera(COLOR);
    LimitFrameRate(camera);
    m_tuning.Set(COLOR, CameraSetting::Exposure, 500.0, START);

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_EQ(camera.GetValue(CameraSetting::Exposure).value, 10.0);
    EXPECT_EQ(camera.GetValue(CameraSetting::FrameRate).value, 12.0);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldSendTheFrameRateOfThePresetAlsoWhenItsExposureTimeAlreadyLowersItThatFar)
{
    // Otherwise the camera would go back to the frame rate from before as soon as the exposure time is short again.
    PresetData dark = GetNut();
    dark.exposureMs = 330.0;
    dark.iFramesPerSecond = 3;
    LoadFile(dark);
    LimitFrameRate(m_connected.GetCamera(COLOR));

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_THAT(GetWrites(COLOR), Contains("Write FrameRate 3"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldNotSendAFrameRateThatTheCameraUsesButWouldRefuse)
{
    // The camera sends 0.9998 images per second during this exposure time, and would refuse 1.
    PresetData slow = GetNut();
    slow.exposureMs = 1000.0;
    slow.iFramesPerSecond = 1;
    LoadFile(slow);
    LimitFrameRate(m_connected.GetCamera(COLOR));

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 1000", "Write Gain 6", "Write BalanceRed 30", "Write BalanceBlue 80"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldSendTheOtherValuesWhenSomeAreOutOfRange)
{
    PresetData strange = GetNut();
    strange.gainDb = 30.0;
    strange.balance = PresetBalance{.red = 1000.0, .blue = 80.0};
    LoadFile(strange);

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 9.5", "Write FrameRate 3", "Write BalanceBlue 80"));
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<PresetValueOutOfRange>(FieldsAre("metal nut", CameraSetting::BalanceRed, GetCamera(COLOR)))));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] preset_value_out_of_range preset=\"metal nut\" name=gain_db camera=5MP_1 cause=\"30 is not between 0 and 20.8\"",
                                                 "[warning] preset_value_out_of_range preset=\"metal nut\" name=balance_red camera=5MP_1 cause=\"1000 is not between 0 and 959\"",
                                                 "[info] preset_loaded preset=\"metal nut\" camera=5MP_1"));
}

TEST_F(CCameraTuningTest, shouldSendTheOtherValuesWhenTheCameraRefusesOne)
{
    LoadFile(GetNut());
    m_connected.GetCamera(COLOR).SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_THAT(GetWrites(COLOR), Contains("Write BalanceBlue 80"));
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::Gain, 0.0))));
}

TEST_F(CCameraTuningTest, shouldSendNothingMoreWhenTheCameraStopsAnswering)
{
    // Its exposure time lowers the frame rate, but the lost images are not looked at either.
    PresetData dark = GetNut();
    dark.exposureMs = 330.0;
    LoadFile(dark);
    LimitFrameRate(m_connected.GetCamera(COLOR));
    m_connected.GetCamera(COLOR).SetOnWrite([this](CameraSetting setting, double /*value*/) { m_connected.GetCamera(COLOR).SetResponding(setting != CameraSetting::Gain); });

    m_tuning.LoadPreset(COLOR, "metal nut", START);

    EXPECT_EQ(m_connected.GetCamera(COLOR).GetCalls().back(), "Write Gain 6");
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR), CameraSetting::Gain, 0.0)))));
    EXPECT_THAT(m_logger.GetLines(), Not(Contains(StartsWith("[info] preset_loaded"))));
}

TEST_F(CCameraTuningTest, shouldLeaveOutTheWhiteBalanceWhenAColorCameraWasSetToSendGreyImages)
{
    const std::string sSerialNumber = "SERIAL4"; // Of the same model as COLOR.
    m_connected.GetCamera(sSerialNumber).SetFormat({.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 5'013'504});
    m_connected.Connect(sSerialNumber, START);
    LoadFile(GetNut());

    m_tuning.LoadPreset(sSerialNumber, "metal nut", START);

    EXPECT_THAT(GetWrites(sSerialNumber), ElementsAre("Write Exposure 9.5", "Write Gain 6", "Write FrameRate 3"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldStartWithTheSavedPresets)
{
    m_repository.SetLoadResult(std::vector{CCameraPreset::Create(GetNut()).value()});

    EXPECT_THAT(m_tuning.StartUp(), ElementsAre(CCameraPreset::Create(GetNut()).value()));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraTuningTest, shouldStartWithoutPresetsWhenTheyCannotBeRead)
{
    m_repository.SetLoadResult(std::unexpected{"damaged"});

    EXPECT_THAT(m_tuning.StartUp(), IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<PresetsUnreadable>(_)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] presets_unreadable cause=damaged"));
}

TEST_F(CCameraTuningTest, shouldDoNothingWithACameraThatIsNotConnected)
{
    LoadFile(GetNut());
    m_connected.GetRoster().MarkLost(COLOR, START);
    const std::vector<std::string> callsBefore = m_connected.GetCamera(COLOR).GetCalls();
    m_notices.ShowLogged(ImagesNotReceived{.camera = GetCamera(COLOR), .lostCount = 7});

    m_tuning.Set(COLOR, CameraSetting::Exposure, 12.5, START);
    m_tuning.HalveFrameRate(COLOR, START);
    m_tuning.BalanceOnce(COLOR, START);
    m_tuning.StopBalance(COLOR);
    m_tuning.LoadPreset(COLOR, "metal nut", START);
    EXPECT_EQ(m_tuning.SavePreset(COLOR, "cable"), std::nullopt);

    EXPECT_EQ(m_connected.GetCamera(COLOR).GetCalls(), callsBefore);
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<ImagesNotReceived>(_)));
}
