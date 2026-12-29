#include "CameraPreset.h"

#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <string>

#include <gtest/gtest.h>

static constexpr double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();
static constexpr double ENDLESS = std::numeric_limits<double>::infinity();

static PresetData MakeValidData()
{
    return PresetData{.sModel = "MODEL-12",
                      .sName = "metal nut",
                      .exposureMs = 9.5,
                      .gainDb = 1.25,
                      .iFramesPerSecond = 3,
                      .balance = PresetBalance{.red = 24.0, .blue = 94.0},
                      .savedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 11, .iUtcOffsetMinutes = 540}};
}

/**
 * @brief Change valid values and try to make a preset from them.
 * @return Name of the wrong value, or an empty text when the preset was made.
 */
static std::string FindWrongValue(const std::function<void(PresetData&)>& change)
{
    PresetData data = MakeValidData();
    change(data);
    const std::expected<CCameraPreset, std::string> preset = CCameraPreset::Create(data);
    return preset.has_value() ? "" : preset.error();
}

static std::string FindWrongValueWithName(const std::string& sName)
{
    return FindWrongValue([&sName](PresetData& data) { data.sName = sName; });
}

static std::string FindWrongValueWithBalance(double red, double blue)
{
    return FindWrongValue([red, blue](PresetData& data) { data.balance = PresetBalance{.red = red, .blue = blue}; });
}

TEST(CameraPresetTest, shouldKeepTheValuesItWasMadeFrom)
{
    const PresetData data = MakeValidData();

    const std::expected<CCameraPreset, std::string> preset = CCameraPreset::Create(data);

    ASSERT_TRUE(preset.has_value()) << preset.error();
    EXPECT_EQ(preset->GetData(), data);
}

TEST(CameraPresetTest, shouldBeEqualOnlyWithTheSameValues)
{
    const PresetData data = MakeValidData();
    PresetData otherData = data;
    otherData.balance->blue = 95.0;

    EXPECT_EQ(CCameraPreset::Create(data), CCameraPreset::Create(data));
    EXPECT_NE(CCameraPreset::Create(data), CCameraPreset::Create(otherData));
}

TEST(CameraPresetTest, shouldHaveNoWhiteBalanceForACameraWithoutColor)
{
    PresetData data = MakeValidData();
    data.balance = std::nullopt;

    const std::expected<CCameraPreset, std::string> preset = CCameraPreset::Create(data);

    ASSERT_TRUE(preset.has_value()) << preset.error();
    EXPECT_EQ(preset->GetData().balance, std::nullopt);
}

TEST(CameraPresetTest, shouldRejectAnEmptyModelName)
{
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.sModel.clear(); }), "model");
}

TEST(CameraPresetTest, shouldTrimItsName)
{
    PresetData data = MakeValidData();
    data.sName = "  metal nut \n";

    const std::expected<CCameraPreset, std::string> preset = CCameraPreset::Create(data);

    ASSERT_TRUE(preset.has_value()) << preset.error();
    EXPECT_EQ(preset->GetData().sName, "metal nut");
}

TEST(CameraPresetTest, shouldRejectANameOfNothingButBlanks)
{
    EXPECT_EQ(FindWrongValueWithName(""), "name");
    EXPECT_EQ(FindWrongValueWithName("  \t\n"), "name");
}

TEST(CameraPresetTest, shouldRejectANameWithAControlCharacter)
{
    for (const std::string& sName : {std::string{"a\0z", 3}, std::string{"a\x01z"}, std::string{"a\vz"}, std::string{"a\x1fz"}, std::string{"a\x7fz"}, std::string{"\x01"}})
    {
        EXPECT_EQ(FindWrongValueWithName(sName), "name") << testing::PrintToString(sName);
    }
}

TEST(CameraPresetTest, shouldAcceptTabsLineBreaksAndLettersOfAnyLanguageInTheName)
{
    for (const std::string sName : {"a\tb\nc\r\nd", "금속 부품 · 기본", "~"})
    {
        EXPECT_EQ(FindWrongValueWithName(sName), "") << sName;
    }
}

TEST(CameraPresetTest, shouldRejectANameOfMoreThan4000BytesWithoutTheBlanksAtItsEnds)
{
    std::string sKoreanName;
    for (int i = 0; i < 1334; ++i)
    {
        sKoreanName += "가"; // three bytes
    }

    EXPECT_EQ(FindWrongValueWithName(std::string(4000, 'a')), "");
    EXPECT_EQ(FindWrongValueWithName(" " + std::string(4000, 'a') + " "), "");
    EXPECT_EQ(FindWrongValueWithName(std::string(4001, 'a')), "name");
    EXPECT_EQ(FindWrongValueWithName(sKoreanName), "name");
}

TEST(CameraPresetTest, shouldRejectAnExposureTimeThatIsNotAboveZero)
{
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.exposureMs = 0.0; }), "exposure_ms");
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.exposureMs = -9.5; }), "exposure_ms");
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.exposureMs = 0.001; }), "");
}

TEST(CameraPresetTest, shouldRejectLessThanOneImagePerSecond)
{
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.iFramesPerSecond = 0; }), "frames_per_second");
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.iFramesPerSecond = -1; }), "frames_per_second");
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.iFramesPerSecond = 1; }), "");
}

TEST(CameraPresetTest, shouldRejectAWhiteBalanceBelowZero)
{
    EXPECT_EQ(FindWrongValueWithBalance(-0.5, 94.0), "balance_red");
    EXPECT_EQ(FindWrongValueWithBalance(24.0, -0.5), "balance_blue");
    EXPECT_EQ(FindWrongValueWithBalance(0.0, 0.0), "");
}

TEST(CameraPresetTest, shouldAcceptAnyFiniteGain)
{
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.gainDb = 0.0; }), "");
    EXPECT_EQ(FindWrongValue([](PresetData& data) { data.gainDb = -6.0; }), "");
}

TEST(CameraPresetTest, shouldRejectNumbersThatAreNotFinite)
{
    for (const double number : {NOT_A_NUMBER, ENDLESS, -ENDLESS})
    {
        SCOPED_TRACE(number);
        EXPECT_EQ(FindWrongValue([number](PresetData& data) { data.exposureMs = number; }), "exposure_ms");
        EXPECT_EQ(FindWrongValue([number](PresetData& data) { data.gainDb = number; }), "gain_db");
        EXPECT_EQ(FindWrongValueWithBalance(number, 94.0), "balance_red");
        EXPECT_EQ(FindWrongValueWithBalance(24.0, number), "balance_blue");
    }
}

TEST(CameraPresetTest, shouldNameTheFirstOfSeveralWrongValues)
{
    EXPECT_EQ(FindWrongValue([](PresetData& data) {
                  data.iFramesPerSecond = 0;
                  data.exposureMs = 0.0;
              }),
              "exposure_ms");
}

TEST(PresetNameTest, shouldLoseTheBlanksAtBothEnds)
{
    EXPECT_EQ(presets::TrimName("  metal nut "), "metal nut");
    EXPECT_EQ(presets::TrimName("\t\r\nmetal nut\r\n"), "metal nut");
    // A no-break space, which Option and the space bar type on macOS, and the wide space of East Asian text.
    EXPECT_EQ(presets::TrimName("\u00A0 metal nut\u3000\u00A0"), "metal nut");
}

TEST(PresetNameTest, shouldKeepEverythingBetweenTheEnds)
{
    EXPECT_EQ(presets::TrimName("metal nut"), "metal nut");
    EXPECT_EQ(presets::TrimName(" 금속  부품\t\u00A0기본 "), "금속  부품\t\u00A0기본");
}

TEST(PresetNameTest, shouldBeEmptyWhenThereAreOnlyBlanks)
{
    EXPECT_EQ(presets::TrimName(""), "");
    EXPECT_EQ(presets::TrimName(" \t\u3000 "), "");
}
