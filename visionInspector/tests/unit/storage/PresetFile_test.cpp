#include "PresetFile.h"

#include <expected>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraPreset.h"
#include "LocalTime.h"
#include "TempFolder.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::StartsWith;
using testing::UnorderedElementsAre;

/** @brief Make the values that `GetValidValues` has as JSON. */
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

static CCameraPreset MakePreset(const PresetData& data)
{
    return CCameraPreset::Create(data).value();
}

class CPresetFileTest : public testing::Test
{
protected:
    /** @brief Load like the next start of the program, which knows nothing but the file. */
    [[nodiscard]] std::expected<std::vector<CCameraPreset>, std::string> Load() const
    {
        return CPresetFile{m_programFolder}.Load();
    }

    [[nodiscard]] std::expected<void, std::string> Save(const std::vector<CCameraPreset>& presets) const
    {
        return CPresetFile{m_programFolder}.Save(presets);
    }

    /** @brief Make the file as a person or another version could have left it. */
    void WriteFile(const std::string& sText) const
    {
        std::filesystem::create_directories(m_programFolder);
        std::ofstream{m_file, std::ios::binary} << sText;
    }

    const CTempFolder m_tempFolder;
    const std::filesystem::path m_programFolder = m_tempFolder.GetPath() / "VisionInspector";
    const std::filesystem::path m_file = m_programFolder / "camera-presets.json";
    const CCameraPreset m_nut = MakePreset(MakeValidData());
};

TEST_F(CPresetFileTest, shouldHaveNoPresetsBeforeTheFirstSave)
{
    EXPECT_THAT(Load().value(), IsEmpty());
}

TEST_F(CPresetFileTest, shouldLoadWhatWasSaved)
{
    PresetData withoutColor = MakeValidData();
    withoutColor.sModel = "MODEL-5";
    withoutColor.balance = std::nullopt;
    PresetData otherName = MakeValidData();
    otherName.sName = "cable";

    ASSERT_TRUE(Save({m_nut, MakePreset(withoutColor), MakePreset(otherName)}));

    EXPECT_THAT(Load().value(), UnorderedElementsAre(m_nut, MakePreset(withoutColor), MakePreset(otherName)));
}

TEST_F(CPresetFileTest, shouldLoadThatThereAreNoPresets)
{
    ASSERT_TRUE(Save({}));

    EXPECT_THAT(ReadText(m_file), HasSubstr(R"("presets": [)"));
    EXPECT_THAT(Load().value(), IsEmpty());
}

TEST_F(CPresetFileTest, shouldSaveATimeWithMilliseconds)
{
    PresetData data = MakeValidData();
    data.savedAt.iMillisecond = 412;

    const std::expected<void, std::string> saved = Save({MakePreset(data)});

    ASSERT_TRUE(saved) << saved.error();
    EXPECT_THAT(ReadText(m_file), HasSubstr(R"("saved_at": "2026-12-29T14:03:11+09:00")"));
    EXPECT_THAT(Load().value(), ElementsAre(m_nut));
}

TEST_F(CPresetFileTest, shouldKeepEveryDigitOfTheValues)
{
    PresetData data = MakeValidData();
    data.exposureMs = 1.0 / 3.0;
    data.gainDb = -5.949999999999999;
    data.iFramesPerSecond = std::numeric_limits<int>::max();
    data.balance = PresetBalance{.red = std::numeric_limits<double>::denorm_min(), .blue = std::numeric_limits<double>::max()};

    ASSERT_TRUE(Save({MakePreset(data)}));

    EXPECT_THAT(Load().value(), ElementsAre(MakePreset(data)));
}

TEST_F(CPresetFileTest, shouldKeepEveryCharacterOfTheName)
{
    // The second is how macOS may write Korean, with a character for each letter of a syllable.
    for (const std::string sName : {"금속 부품 · 기본", "\u1102\u1165\u1110\u1173", "a \"quoted\" \\ name/\n\tb"})
    {
        PresetData data = MakeValidData();
        data.sName = sName;

        ASSERT_TRUE(Save({MakePreset(data)}));

        EXPECT_THAT(Load().value(), ElementsAre(MakePreset(data))) << sName;
    }
}

TEST_F(CPresetFileTest, shouldSaveTheValuesOfTheDataModel)
{
    ASSERT_TRUE(Save({m_nut}));

    const std::string sText = ReadText(m_file);
    EXPECT_THAT(sText, HasSubstr(R"("format": 1)"));
    EXPECT_THAT(sText, HasSubstr(R"("presets": [)"));
    EXPECT_THAT(sText, HasSubstr(R"("model": "MODEL-12")"));
    EXPECT_THAT(sText, HasSubstr(R"("name": "metal nut")"));
    EXPECT_THAT(sText, HasSubstr(R"("exposure_ms": 9.5)"));
    EXPECT_THAT(sText, HasSubstr(R"("gain_db": 1.25)"));
    EXPECT_THAT(sText, HasSubstr(R"("frames_per_second": 3)"));
    EXPECT_THAT(sText, HasSubstr(R"("balance_red": 24)"));
    EXPECT_THAT(sText, HasSubstr(R"("balance_blue": 94)"));
    EXPECT_THAT(sText, HasSubstr(R"("saved_at": "2026-12-29T14:03:11+09:00")"));
}

TEST_F(CPresetFileTest, shouldSaveNoWhiteBalanceForACameraWithoutColor)
{
    PresetData data = MakeValidData();
    data.balance = std::nullopt;

    ASSERT_TRUE(Save({MakePreset(data)}));

    const std::string sText = ReadText(m_file);
    EXPECT_THAT(sText, HasSubstr(R"("balance_red": null)"));
    EXPECT_THAT(sText, HasSubstr(R"("balance_blue": null)"));
}

struct SavedTime
{
    LocalTime time;    ///< When a preset was saved
    std::string sText; ///< The same time in the file
};

TEST_F(CPresetFileTest, shouldSaveTheTimeWithItsOffset)
{
    for (const SavedTime& saved : {SavedTime{{.iYear = 2027, .iMonth = 1, .iDay = 2, .iHour = 0, .iMinute = 0, .iSecond = 0, .iUtcOffsetMinutes = 0}, "2027-01-02T00:00:00+00:00"},
                                   SavedTime{{.iYear = 2028, .iMonth = 2, .iDay = 29, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = 840}, "2028-02-29T23:59:59+14:00"},
                                   SavedTime{{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 4, .iMinute = 5, .iSecond = 6, .iUtcOffsetMinutes = -210}, "2026-12-29T04:05:06-03:30"}})
    {
        PresetData data = MakeValidData();
        data.savedAt = saved.time;

        ASSERT_TRUE(Save({MakePreset(data)}));

        EXPECT_THAT(ReadText(m_file), HasSubstr(saved.sText));
        EXPECT_THAT(Load().value(), ElementsAre(MakePreset(data))) << saved.sText;
    }
}

TEST_F(CPresetFileTest, shouldLoadTheExampleOfTheDataModel)
{
    WriteFile(R"({
  "format": 1,
  "presets": [
    {
      "model": "MODEL-12",
      "name": "금속 부품 · 기본",
      "exposure_ms": 9.5,
      "gain_db": 0.0,
      "frames_per_second": 1,
      "balance_red": 24.0,
      "balance_blue": 94.0,
      "saved_at": "2026-12-29T14:03:11+09:00"
    }
  ]
}
)");

    PresetData expected = MakeValidData();
    expected.sName = "금속 부품 · 기본";
    expected.gainDb = 0.0;
    expected.iFramesPerSecond = 1;
    EXPECT_THAT(Load().value(), ElementsAre(MakePreset(expected)));
}

TEST_F(CPresetFileTest, shouldReplaceThePresetsBefore)
{
    PresetData changed = MakeValidData();
    changed.exposureMs = 20.0;
    ASSERT_TRUE(Save({m_nut}));

    ASSERT_TRUE(Save({MakePreset(changed)}));

    EXPECT_THAT(Load().value(), ElementsAre(MakePreset(changed)));
    EXPECT_THAT(ListNames(m_programFolder), ElementsAre("camera-presets.json"));
}

TEST_F(CPresetFileTest, shouldKeepThePresetsBeforeWhenSavingFails)
{
    ASSERT_TRUE(Save({m_nut}));
    // A link to itself cannot be opened, so the temporary file cannot be written.
    std::filesystem::create_symlink(m_programFolder / ".tmp-camera-presets.json", m_programFolder / ".tmp-camera-presets.json");

    EXPECT_THAT(Save({}).error_or("saved"), StartsWith("cannot write " + m_file.string() + ": "));

    EXPECT_THAT(Load().value(), ElementsAre(m_nut));
}

struct UnsavablePreset
{
    std::string sName;  ///< Name of the preset
    LocalTime savedAt;  ///< When it was saved
    std::string sCause; ///< Cause for the log
};

TEST_F(CPresetFileTest, shouldNotSaveWhatTheNextStartWouldNotLoadTheSame)
{
    ASSERT_TRUE(Save({m_nut}));
    const std::string sTextBefore = ReadText(m_file);
    const LocalTime savedAt = MakeValidData().savedAt;

    // Qt drops a byte order mark at the start of a text.
    for (const UnsavablePreset& unsavable : {UnsavablePreset{"\uFEFFmetal nut", savedAt, "preset 2 has the model and the name of another one"},
                                             UnsavablePreset{"\uFEFF", savedAt, "name of preset 2 is missing or not valid"},
                                             UnsavablePreset{"\uFEFFcable", savedAt, "the presets would not be the same when they are loaded"},
                                             UnsavablePreset{"cable", LocalTime{}, "saved_at of preset 2 is missing or not valid"}})
    {
        PresetData data = MakeValidData();
        data.sName = unsavable.sName;
        data.savedAt = unsavable.savedAt;

        EXPECT_EQ(Save({m_nut, MakePreset(data)}).error_or("saved"), unsavable.sCause);

        EXPECT_EQ(ReadText(m_file), sTextBefore) << unsavable.sCause;
    }
}

TEST_F(CPresetFileTest, shouldReplaceAFileThatCannotBeRead)
{
    WriteFile("not json");

    ASSERT_TRUE(Save({m_nut}));

    EXPECT_THAT(Load().value(), ElementsAre(m_nut));
}

TEST_F(CPresetFileTest, shouldTellThatTheFileCannotBeOpened)
{
    // A link to itself can be neither opened nor called missing.
    std::filesystem::create_directories(m_programFolder);
    std::filesystem::create_symlink(m_file, m_file);

    EXPECT_EQ(Load().error_or(std::string{"loaded"}), "cannot open " + m_file.string() + ": Too many levels of symbolic links");
}

struct PresetValue
{
    std::string sName; ///< Name of the value in the file
    std::string sJson; ///< The value as JSON
};

/** @brief Get the values of `MakeValidData` as JSON. */
static std::vector<PresetValue> GetValidValues()
{
    return {{"model", R"("MODEL-12")"},
            {"name", R"("metal nut")"},
            {"exposure_ms", "9.5"},
            {"gain_db", "1.25"},
            {"frames_per_second", "3"},
            {"balance_red", "24.0"},
            {"balance_blue", "94.0"},
            {"saved_at", R"("2026-12-29T14:03:11+09:00")"}};
}

static std::string MakeObject(const std::vector<PresetValue>& values)
{
    std::string sObject;
    for (const PresetValue& value : values)
    {
        sObject += (sObject.empty() ? "{\"" : ", \"") + value.sName + "\": " + value.sJson;
    }
    return sObject + "}";
}

/** @brief Make a preset of a file in which one value is another one. */
static std::string MakeObjectWith(const std::string& sName, const std::string& sJson)
{
    std::vector<PresetValue> values = GetValidValues();
    for (PresetValue& value : values)
    {
        if (value.sName == sName)
        {
            value.sJson = sJson;
        }
    }
    return MakeObject(values);
}

static std::string MakeFile(const std::string& sPresets)
{
    return R"({"format": 1, "presets": [)" + sPresets + "]}";
}

TEST_F(CPresetFileTest, shouldIgnoreValuesThatItDoesNotKnow)
{
    std::vector<PresetValue> values = GetValidValues();
    values.push_back({"gamma", R"({"on": true})"});
    WriteFile(R"({"format": 1, "theme": "dark", "presets": [)" + MakeObject(values) + "]}");

    EXPECT_THAT(Load().value(), ElementsAre(m_nut));
}

TEST_F(CPresetFileTest, shouldLoadTheLowestValues)
{
    WriteFile(MakeFile(MakeObjectWith("balance_red", "0") + ", " + MakeObject({{"model", R"("M")"}, {"name", R"(" n ")"}, {"exposure_ms", "1e-3"}, {"gain_db", "-2"}, {"frames_per_second", "1"}, {"balance_red", "null"}, {"balance_blue", "null"}, {"saved_at", R"("2026-12-29T14:03:11+09:00")"}})));

    PresetData withoutRed = MakeValidData();
    withoutRed.balance->red = 0.0;
    const PresetData withoutColor{.sModel = "M", .sName = "n", .exposureMs = 0.001, .gainDb = -2.0, .iFramesPerSecond = 1, .balance = std::nullopt, .savedAt = MakeValidData().savedAt};
    EXPECT_THAT(Load().value(), UnorderedElementsAre(MakePreset(withoutRed), MakePreset(withoutColor)));
}

struct UnreadablePresets
{
    std::string sTest;  ///< Name of the test
    std::string sText;  ///< Text of the file
    std::string sCause; ///< Part of the cause for the log
};

static void PrintTo(const UnreadablePresets& file, std::ostream* pStream)
{
    *pStream << file.sTest;
}

class CUnreadablePresetFileTest : public CPresetFileTest,
                                  public testing::WithParamInterface<UnreadablePresets>
{
};

TEST_P(CUnreadablePresetFileTest, shouldTellTheCauseAndLeaveTheFileAsItIs)
{
    WriteFile(GetParam().sText);

    const std::expected<std::vector<CCameraPreset>, std::string> loaded = Load();

    ASSERT_FALSE(loaded.has_value());
    EXPECT_THAT(loaded.error(), HasSubstr(GetParam().sCause));
    EXPECT_EQ(ReadText(m_file), GetParam().sText);
    EXPECT_THAT(ListNames(m_programFolder), ElementsAre("camera-presets.json"));
}

/** @brief Get the name of a test from its file. */
static std::string GetName(const testing::TestParamInfo<UnreadablePresets>& info)
{
    return info.param.sTest;
}

INSTANTIATE_TEST_SUITE_P(Broken, CUnreadablePresetFileTest,
                         testing::Values(
                             UnreadablePresets{"Empty", "", "not JSON"},
                             UnreadablePresets{"Cut", R"({"format": 1, "presets": [{"model": "MOD)", "not JSON"},
                             UnreadablePresets{"MoreAfterTheEnd", MakeFile("") + "}", "not JSON"},
                             UnreadablePresets{"NotUtf8", MakeFile(MakeObjectWith("name", "\"\xB3\xCA\xC6\xAE\"")), "not JSON"},
                             UnreadablePresets{"NotAnObject", R"(["format", 1])", "format is missing or not 1"},
                             UnreadablePresets{"NoPresets", R"({"format": 1})", "presets is missing or not a list"},
                             UnreadablePresets{"PresetsNotAList", R"({"format": 1, "presets": )" + MakeObject(GetValidValues()) + "}", "presets is missing or not a list"},
                             UnreadablePresets{"PresetNotAnObject", MakeFile(R"("metal nut")"), "of preset 1 is missing or not valid"},
                             UnreadablePresets{"SecondPreset", MakeFile(MakeObject(GetValidValues()) + ", " + MakeObjectWith("exposure_ms", "0")), "exposure_ms of preset 2 is missing or not valid"}),
                         GetName);

static UnreadablePresets WithFormat(const std::string& sTest, const std::string& sJson)
{
    return {sTest, R"({"format": )" + sJson + R"(, "presets": []})", "format is missing or not 1"};
}

INSTANTIATE_TEST_SUITE_P(Format, CUnreadablePresetFileTest,
                         testing::Values(UnreadablePresets{"Missing", R"({"presets": []})", "format is missing or not 1"},
                                         WithFormat("Older", "0"), WithFormat("Newer", "2"), WithFormat("Fraction", "1.5"), WithFormat("Text", R"("1")"), WithFormat("Null", "null")),
                         GetName);

/** @brief Make a file with a preset in which one value is missing. */
static UnreadablePresets Without(const std::string& sName)
{
    std::vector<PresetValue> values = GetValidValues();
    std::erase_if(values, [&sName](const PresetValue& value) { return value.sName == sName; });
    return {sName, MakeFile(MakeObject(values)), sName + " of preset 1 is missing or not valid"};
}

INSTANTIATE_TEST_SUITE_P(Missing, CUnreadablePresetFileTest,
                         testing::Values(Without("model"), Without("name"), Without("exposure_ms"), Without("gain_db"), Without("frames_per_second"), Without("balance_red"), Without("balance_blue"), Without("saved_at")),
                         GetName);

/** @brief Make a file with a preset in which only this value is wrong. */
static UnreadablePresets With(const std::string& sTest, const std::string& sName, const std::string& sJson)
{
    return {sTest, MakeFile(MakeObjectWith(sName, sJson)), sName + " of preset 1 is missing or not valid"};
}

// The large number is 2^32 + 5, which would be 5 if it were cut to 32 bits.
INSTANTIATE_TEST_SUITE_P(Value, CUnreadablePresetFileTest,
                         testing::Values(With("ModelEmpty", "model", R"("")"), With("ModelNumber", "model", "12"), With("NameBlank", "name", R"("  ")"), With("NameNull", "name", "null"),
                                         With("ExposureZero", "exposure_ms", "0"), With("ExposureText", "exposure_ms", R"("9.5")"), With("ExposureNull", "exposure_ms", "null"),
                                         With("GainText", "gain_db", R"("0")"), With("GainNull", "gain_db", "null"), With("GainBoolean", "gain_db", "false"),
                                         With("FramesZero", "frames_per_second", "0"), With("FramesFraction", "frames_per_second", "2.5"), With("FramesTooLarge", "frames_per_second", "4294967301"), With("FramesText", "frames_per_second", R"("3")")),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Balance, CUnreadablePresetFileTest,
                         testing::Values(With("OnlyRedNull", "balance_red", "null"), With("OnlyBlueNull", "balance_blue", "null"), With("RedNegative", "balance_red", "-1"), With("BlueNegative", "balance_blue", "-0.5"),
                                         With("RedText", "balance_red", R"("24")"), With("BlueBoolean", "balance_blue", "true")),
                         GetName);

static UnreadablePresets WithTime(const std::string& sTest, const std::string& sText)
{
    return With(sTest, "saved_at", '"' + sText + '"');
}

INSTANTIATE_TEST_SUITE_P(SavedAt, CUnreadablePresetFileTest,
                         testing::Values(With("Null", "saved_at", "null"), With("Number", "saved_at", "2026"), WithTime("Empty", ""), WithTime("NotATime", "yesterday"), WithTime("OnlyDate", "2026-12-29"),
                                         WithTime("NoOffset", "2026-12-29T14:03:11"), WithTime("Slashes", "2026/12/29T14:03:11+09:00"), WithTime("More", "2026-12-29T14:03:11+09:00 "), WithTime("NoSuchDay", "2026-02-29T14:03:11+09:00"),
                                         WithTime("NoSuchMonth", "2026-13-01T14:03:11+09:00"), WithTime("NoSuchHour", "2026-12-29T25:03:11+09:00"), WithTime("NoSuchOffset", "2026-12-29T14:03:11+09:60")),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Twice, CUnreadablePresetFileTest,
                         testing::Values(UnreadablePresets{"SameName", MakeFile(MakeObject(GetValidValues()) + ", " + MakeObjectWith("exposure_ms", "20")), "preset 2 has the model and the name of another one"},
                                         UnreadablePresets{"SameNameWithBlanks", MakeFile(MakeObject(GetValidValues()) + ", " + MakeObjectWith("name", R"("metal nut ")")), "preset 2 has the model and the name of another one"}),
                         GetName);
