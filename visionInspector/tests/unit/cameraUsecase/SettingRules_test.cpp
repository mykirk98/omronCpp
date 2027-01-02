#include "SettingRules.h"

#include <optional>

#include <gtest/gtest.h>

#include "CameraSettings.h"

/** @brief Expect a value to be taken together with both ends of the range, but nothing beyond them. */
static void ExpectAcceptedUpToBothEnds(const SettingValue& cameraValue)
{
    EXPECT_TRUE(tuning::IsAccepted(cameraValue, cameraValue.minimum));
    EXPECT_TRUE(tuning::IsAccepted(cameraValue, cameraValue.value));
    EXPECT_TRUE(tuning::IsAccepted(cameraValue, cameraValue.maximum));
    EXPECT_FALSE(tuning::IsAccepted(cameraValue, cameraValue.minimum - 0.001));
    EXPECT_FALSE(tuning::IsAccepted(cameraValue, cameraValue.maximum + 0.001));
}

TEST(SettingRulesTest, shouldStartWithTheMostImagesThatStayWithinTheBytesPerSecond)
{
    EXPECT_EQ(tuning::GetInitialFrameRate(12'288'000, 8.96), 1);
    EXPECT_EQ(tuning::GetInitialFrameRate(5'013'504, 21.95), 3);
    EXPECT_EQ(tuning::GetInitialFrameRate(1'555'200, 70.78), 12);
}

TEST(SettingRulesTest, shouldStartWithARateThatUsesTheBytesPerSecondUpExactly)
{
    EXPECT_EQ(tuning::GetInitialFrameRate(5'000'000, 21.95), 4);
    EXPECT_EQ(tuning::GetInitialFrameRate(5'000'001, 21.95), 3);
}

TEST(SettingRulesTest, shouldStartWithOneImagePerSecondWhenEvenThatIsTooMuch)
{
    EXPECT_EQ(tuning::GetInitialFrameRate(20'000'001, 5.0), 1);
}

TEST(SettingRulesTest, shouldKeepTheRateOfACameraThatAlreadySendsFewer)
{
    EXPECT_EQ(tuning::GetInitialFrameRate(5'013'504, 2.99), std::nullopt);
    EXPECT_EQ(tuning::GetInitialFrameRate(5'013'504, 3.0), 3);
    EXPECT_EQ(tuning::GetInitialFrameRate(20'000'001, 0.5), std::nullopt);
}

// A real camera uses these values when it gets a whole number.
TEST(SettingRulesTest, shouldFindTheWholeRateThatACameraWasGiven)
{
    EXPECT_EQ(tuning::GetWholeFrameRate(0.999998), 1);
    EXPECT_EQ(tuning::GetWholeFrameRate(2.99994), 3);
    EXPECT_EQ(tuning::GetWholeFrameRate(5.99988), 6);
    EXPECT_EQ(tuning::GetWholeFrameRate(11.9996), 12);
    EXPECT_EQ(tuning::GetWholeFrameRate(69.9947), 70);
    EXPECT_EQ(tuning::GetWholeFrameRate(8.0004), 8);
}

TEST(SettingRulesTest, shouldNotFindAWholeRateBelowOneImagePerSecond)
{
    EXPECT_EQ(tuning::GetWholeFrameRate(0.0596), 1);
}

TEST(SettingRulesTest, shouldHalveTheWholeRateAndDropTheFraction)
{
    EXPECT_EQ(tuning::HalveFrameRate(11.9996), 6);
    EXPECT_EQ(tuning::HalveFrameRate(8.0004), 4);
    EXPECT_EQ(tuning::HalveFrameRate(2.99994), 1);
    EXPECT_EQ(tuning::HalveFrameRate(21.954), 11);
}

TEST(SettingRulesTest, shouldNotHalveTheRateBelowOneImagePerSecond)
{
    EXPECT_EQ(tuning::HalveFrameRate(0.999998), 1);
    EXPECT_EQ(tuning::HalveFrameRate(0.5), 1);
}

TEST(SettingRulesTest, shouldLimitTheExposureOnTheScreenToOneSecond)
{
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::Exposure, {.value = 45.345, .minimum = 0.001, .maximum = 16'777.215}),
              (SettingValue{.value = 45.345, .minimum = 0.001, .maximum = 1000.0}));
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::Exposure, {.value = 2000.0, .minimum = 0.001, .maximum = 16'777.215}),
              (SettingValue{.value = 1000.0, .minimum = 0.001, .maximum = 1000.0}));
}

TEST(SettingRulesTest, shouldKeepAnExposureRangeThatEndsBelowOneSecond)
{
    const SettingValue exposure{.value = 45.345, .minimum = 0.001, .maximum = 500.0};

    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::Exposure, exposure), exposure);
}

TEST(SettingRulesTest, shouldOfferWholeImagesPerSecondFromOne)
{
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::FrameRate, {.value = 21.954, .minimum = 0.0596, .maximum = 21.954}),
              (SettingValue{.value = 21.0, .minimum = 1.0, .maximum = 21.0}));
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::FrameRate, {.value = 0.5, .minimum = 0.0596, .maximum = 8.96}),
              (SettingValue{.value = 1.0, .minimum = 1.0, .maximum = 8.0}));
}

TEST(SettingRulesTest, shouldOfferTheNearestWholeRateAsTheValue)
{
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::FrameRate, {.value = 2.99994, .minimum = 0.0596, .maximum = 21.954}),
              (SettingValue{.value = 3.0, .minimum = 1.0, .maximum = 21.0}));
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::FrameRate, {.value = 69.9947, .minimum = 0.0596, .maximum = 70.775}),
              (SettingValue{.value = 70.0, .minimum = 1.0, .maximum = 70.0}));
}

TEST(SettingRulesTest, shouldOfferOnlyOneImagePerSecondWhenALongExposureAllowsNoMore)
{
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::FrameRate, {.value = 0.4, .minimum = 0.0596, .maximum = 0.5}),
              (SettingValue{.value = 1.0, .minimum = 1.0, .maximum = 1.0}));
}

TEST(SettingRulesTest, shouldOfferTheRangeOfTheCameraForTheOtherSettings)
{
    const SettingValue gain{.value = 6.05, .minimum = 0.0, .maximum = 20.8};
    const SettingValue balance{.value = 24.0, .minimum = 0.0, .maximum = 959.0};

    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::Gain, gain), gain);
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::BalanceRed, balance), balance);
    EXPECT_EQ(tuning::GetAdjustable(CameraSetting::BalanceBlue, balance), balance);
}

TEST(SettingRulesTest, shouldAcceptWhatTheCameraTakesAlsoBeyondTheRangeOnTheScreen)
{
    ExpectAcceptedUpToBothEnds({.value = 45.345, .minimum = 0.001, .maximum = 16'777.215});
    ExpectAcceptedUpToBothEnds({.value = 3.0, .minimum = 0.0596, .maximum = 21.954});
}

TEST(SettingRulesTest, shouldFindTheValueOfEachSetting)
{
    const CameraSettings settings{.exposure = {.value = 1.0}, .gain = {.value = 2.0}, .frameRate = {.value = 3.0}, .balance = WhiteBalance{.red = {.value = 4.0}, .blue = {.value = 5.0}}};

    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::Exposure), &settings.exposure);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::Gain), &settings.gain);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::FrameRate), &settings.frameRate);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::BalanceRed), &settings.balance->red);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::BalanceBlue), &settings.balance->blue);
}

TEST(SettingRulesTest, shouldFindNoWhiteBalanceOfAGreyCamera)
{
    const CameraSettings settings;

    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::BalanceRed), nullptr);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::BalanceBlue), nullptr);
    EXPECT_EQ(tuning::FindValue(settings, CameraSetting::FrameRate), &settings.frameRate);
}

TEST(SettingRulesTest, shouldShowAWholeFrameRateWithinTheRangeOnTheScreen)
{
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::FrameRate, {.value = 2.99994, .minimum = 0.0596, .maximum = 21.954}), 3.0);
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::FrameRate, {.value = 21.954, .minimum = 0.0596, .maximum = 21.954}), 21.0);
}

TEST(SettingRulesTest, shouldShowTheOtherValuesAsTheCameraUsesThem)
{
    // The slider ends at one second, but the camera really uses two.
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::Exposure, {.value = 2000.0, .minimum = 0.001, .maximum = 16'777.215}), 2000.0);
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::Gain, {.value = 6.05, .minimum = 0.0, .maximum = 20.8}), 6.05);
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::BalanceRed, {.value = 24.5, .minimum = 0.0, .maximum = 959.0}), 24.5);
    EXPECT_EQ(tuning::GetShownValue(CameraSetting::BalanceBlue, {.value = 94.5, .minimum = 0.0, .maximum = 959.0}), 94.5);
}

TEST(SettingRulesTest, shouldNameEveryValueAsTheLogDoes)
{
    EXPECT_EQ(tuning::GetSettingKey(CameraSetting::Exposure), "exposure_ms");
    EXPECT_EQ(tuning::GetSettingKey(CameraSetting::Gain), "gain_db");
    EXPECT_EQ(tuning::GetSettingKey(CameraSetting::FrameRate), "frames_per_second");
    EXPECT_EQ(tuning::GetSettingKey(CameraSetting::BalanceRed), "balance_red");
    EXPECT_EQ(tuning::GetSettingKey(CameraSetting::BalanceBlue), "balance_blue");
    EXPECT_EQ(tuning::SHOOTING_MODE_KEY, "shooting_mode");
    EXPECT_EQ(tuning::CLOCK_SYNC_KEY, "clock_sync");
}
