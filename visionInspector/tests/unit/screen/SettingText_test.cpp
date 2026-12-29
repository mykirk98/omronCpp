#include "SettingText.h"

#include <string>

#include <QLocale>
#include <gtest/gtest.h>

#include "CameraSettings.h"

/** @brief Write a value the way the screen shows it. */
static std::string GetText(CameraSetting setting, double value)
{
    return GetSettingText(setting, value).toStdString();
}

TEST(SettingTextTest, shouldNameEverySettingAsTheSpecificationSays)
{
    EXPECT_EQ(GetSettingName(CameraSetting::Exposure).toStdString(), "노출 시간");
    EXPECT_EQ(GetSettingName(CameraSetting::Gain).toStdString(), "게인");
    EXPECT_EQ(GetSettingName(CameraSetting::FrameRate).toStdString(), "초당 장수");
    EXPECT_EQ(GetSettingName(CameraSetting::BalanceRed).toStdString(), "화이트 밸런스의 빨강");
    EXPECT_EQ(GetSettingName(CameraSetting::BalanceBlue).toStdString(), "화이트 밸런스의 파랑");
}

TEST(SettingTextTest, shouldWriteTheExposureInThreeSignificantDigits)
{
    EXPECT_EQ(GetText(CameraSetting::Exposure, 45.345), "45.3 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 123.456), "123 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 0.012345), "0.0123 ms");
}

TEST(SettingTextTest, shouldWriteTheExposureWithoutZerosAtTheEndOfTheFraction)
{
    EXPECT_EQ(GetText(CameraSetting::Exposure, 9.5), "9.5 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 0.25), "0.25 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 8.0), "8 ms");
}

TEST(SettingTextTest, shouldWriteTheShortestAndTheLongestExposureWithoutAnExponent)
{
    EXPECT_EQ(GetText(CameraSetting::Exposure, 0.001), "0.001 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 1000.0), "1000 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 16'777.215), "16800 ms");
}

TEST(SettingTextTest, shouldKeepThreeSignificantDigitsWhenRoundingAddsADigit)
{
    EXPECT_EQ(GetText(CameraSetting::Exposure, 0.9996), "1 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 9.996), "10 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 99.96), "100 ms");
    EXPECT_EQ(GetText(CameraSetting::Exposure, 999.6), "1000 ms");
}

TEST(SettingTextTest, shouldWriteTheGainWithOneDecimal)
{
    EXPECT_EQ(GetText(CameraSetting::Gain, 0.0), "0.0 dB");
    EXPECT_EQ(GetText(CameraSetting::Gain, 6.0), "6.0 dB");
    EXPECT_EQ(GetText(CameraSetting::Gain, 20.8), "20.8 dB");
}

// A real camera uses these values when it gets a whole number.
TEST(SettingTextTest, shouldWriteTheFrameRateAsTheNearestWholeNumber)
{
    EXPECT_EQ(GetText(CameraSetting::FrameRate, 2.99994), "3장");
    EXPECT_EQ(GetText(CameraSetting::FrameRate, 8.0004), "8장");
}

TEST(SettingTextTest, shouldWriteTheWhiteBalanceAsTheNumberOfTheCamera)
{
    EXPECT_EQ(GetText(CameraSetting::BalanceRed, 24.0), "24");
    EXPECT_EQ(GetText(CameraSetting::BalanceBlue, 94.0), "94");
}

TEST(SettingTextTest, shouldWriteAPointOnAComputerThatWritesAComma)
{
    const QLocale before;
    QLocale::setDefault(QLocale{QLocale::German});
    const std::string sExposure = GetText(CameraSetting::Exposure, 9.5);
    const std::string sGain = GetText(CameraSetting::Gain, 6.0);
    QLocale::setDefault(before);

    EXPECT_EQ(sExposure, "9.5 ms");
    EXPECT_EQ(sGain, "6.0 dB");
}
