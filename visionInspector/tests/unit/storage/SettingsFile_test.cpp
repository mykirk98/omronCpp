#include "SettingsFile.h"

#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include "Mode.h"
#include "Sensitivity.h"
#include "Settings.h"

using testing::ElementsAre;
using testing::Eq;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::Optional;
using testing::StartsWith;

static CSensitivity MakeSensitivity(int iLevel)
{
    return CSensitivity::FromLevel(iLevel).value();
}

/** @brief Make settings of which every value differs from the initial one. */
static Settings MakeUsedSettings()
{
    return Settings{.mode = Mode::Live, .datasetFolder = "/images/metal_nut", .cameraSerial = "SERIAL_A", .sensitivity = MakeSensitivity(8)};
}

/** @brief Match settings by all their values; a new value in `Settings` breaks the build here. */
static testing::Matcher<const Settings&> Equals(const Settings& expected)
{
    return FieldsAre(expected.mode, expected.datasetFolder, expected.cameraSerial, expected.sensitivity);
}

static std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

static std::vector<std::string> ListNames(const std::filesystem::path& folder)
{
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{folder})
    {
        names.push_back(entry.path().filename().string());
    }

    return names;
}

class CSettingsFileTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-settings-file-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
        m_programFolder = m_folder / "VisionInspector";
        m_file = m_programFolder / "settings.json";
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    /** @brief Load like the next start of the program, which knows nothing but the file. */
    [[nodiscard]] std::expected<std::optional<Settings>, std::string> Load() const
    {
        return CSettingsFile{m_programFolder}.Load();
    }

    [[nodiscard]] std::expected<void, std::string> Save(const Settings& settings) const
    {
        return CSettingsFile{m_programFolder}.Save(settings);
    }

    /** @brief Make the file as another program or another version could have left it. */
    void WriteFile(const std::string& sText) const
    {
        std::filesystem::create_directories(m_programFolder);
        std::ofstream{m_file, std::ios::binary} << sText;
    }

    std::filesystem::path m_folder;
    std::filesystem::path m_programFolder;
    std::filesystem::path m_file;
};

TEST_F(CSettingsFileTest, shouldHaveNoSettingsBeforeTheFirstSave)
{
    EXPECT_THAT(Load().value(), Eq(std::nullopt));
}

TEST_F(CSettingsFileTest, shouldLoadWhatWasSaved)
{
    ASSERT_TRUE(Save(MakeUsedSettings()));

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
}

TEST_F(CSettingsFileTest, shouldLoadThatNothingWasSelected)
{
    const Settings settings{.mode = Mode::Dataset, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = MakeSensitivity(3)};

    ASSERT_TRUE(Save(settings));

    EXPECT_THAT(Load().value(), Optional(Equals(settings)));
}

TEST_F(CSettingsFileTest, shouldKeepEveryCharacterOfTheFolder)
{
    // The second is how macOS may write Korean, with a character for each letter of a syllable.
    for (const std::string sFolder : {"/데이터셋/금속 너트", "/\u1102\u1165\u1110\u1173", "/a \"quoted\" \\ name/\n"})
    {
        Settings settings = MakeUsedSettings();
        settings.datasetFolder = sFolder;

        ASSERT_TRUE(Save(settings));

        EXPECT_THAT(Load().value(), Optional(Equals(settings))) << sFolder;
    }
}

TEST_F(CSettingsFileTest, shouldReplaceTheSettingsBefore)
{
    ASSERT_TRUE(Save(Settings{}));

    ASSERT_TRUE(Save(MakeUsedSettings()));

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
    EXPECT_THAT(ListNames(m_programFolder), ElementsAre("settings.json"));
}

TEST_F(CSettingsFileTest, shouldSaveTheValuesOfTheDataModel)
{
    ASSERT_TRUE(Save(Settings{.mode = Mode::Live, .datasetFolder = "/images/너트", .cameraSerial = std::nullopt, .sensitivity = MakeSensitivity(8)}));

    const std::string sText = ReadText(m_file);
    EXPECT_THAT(sText, HasSubstr(R"("format": 1)"));
    EXPECT_THAT(sText, HasSubstr(R"("mode": "live")"));
    EXPECT_THAT(sText, HasSubstr(R"("dataset_folder": "/images/너트")"));
    EXPECT_THAT(sText, HasSubstr(R"("camera_serial": null)"));
    EXPECT_THAT(sText, HasSubstr(R"("sensitivity": 8)"));
}

TEST_F(CSettingsFileTest, shouldLoadTheExampleOfTheDataModel)
{
    WriteFile(R"({
  "format": 1,
  "mode": "dataset",
  "dataset_folder": "/Users/name/Datasets/mvtec_ad/metal_nut/test",
  "camera_serial": null,
  "sensitivity": 5
}
)");

    EXPECT_THAT(Load().value(), Optional(Equals(Settings{.mode = Mode::Dataset, .datasetFolder = "/Users/name/Datasets/mvtec_ad/metal_nut/test", .cameraSerial = std::nullopt, .sensitivity = MakeSensitivity(5)})));
}

TEST_F(CSettingsFileTest, shouldIgnoreValuesThatItDoesNotKnow)
{
    WriteFile(R"({"format": 1, "mode": "live", "dataset_folder": "/images/metal_nut", "camera_serial": "SERIAL_A", "sensitivity": 8, "theme": {"dark": true}})");

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
}

TEST_F(CSettingsFileTest, shouldLoadTheLowestAndTheHighestSensitivity)
{
    for (const int iLevel : {1, 10})
    {
        WriteFile(R"({"format": 1, "mode": "dataset", "dataset_folder": null, "camera_serial": null, "sensitivity": )" + std::to_string(iLevel) + "}");

        EXPECT_THAT(Load().value(), Optional(Equals(Settings{.sensitivity = MakeSensitivity(iLevel)})));
    }
}

TEST_F(CSettingsFileTest, shouldTellThatTheFileCannotBeOpened)
{
    // A link to itself can be neither opened nor called missing.
    std::filesystem::create_directories(m_programFolder);
    std::filesystem::create_symlink(m_file, m_file);

    EXPECT_EQ(Load().error_or("loaded"), "cannot open " + m_file.string() + ": Too many levels of symbolic links");
}

TEST_F(CSettingsFileTest, shouldNotTakeAFolderForSettings)
{
    std::filesystem::create_directories(m_file);

    EXPECT_EQ(Load().error_or("loaded"), "nothing to read in " + m_file.string());
}

TEST_F(CSettingsFileTest, shouldReplaceAFileThatCannotBeRead)
{
    WriteFile("not json");

    ASSERT_TRUE(Save(MakeUsedSettings()));

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
}

TEST_F(CSettingsFileTest, shouldKeepTheSettingsBeforeWhenSavingFails)
{
    ASSERT_TRUE(Save(MakeUsedSettings()));
    // A link to itself cannot be opened, so the temporary file cannot be written.
    std::filesystem::create_symlink(m_programFolder / ".tmp-settings.json", m_programFolder / ".tmp-settings.json");

    EXPECT_THAT(Save(Settings{}).error_or("saved"), StartsWith("cannot write " + m_file.string() + ": "));

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
}

TEST_F(CSettingsFileTest, shouldTellThatTheFolderCannotBeCreated)
{
    std::ofstream{m_programFolder} << "a file";

    EXPECT_THAT(Save(MakeUsedSettings()).error_or("saved"), StartsWith("cannot create " + m_programFolder.string() + ": "));
}

TEST_F(CSettingsFileTest, shouldNotSaveWhatTheNextStartCouldNotLoad)
{
    ASSERT_TRUE(Save(MakeUsedSettings()));

    EXPECT_EQ(Save(Settings{.datasetFolder = "metal_nut"}).error_or("saved"), "dataset_folder is not a full path or null");

    EXPECT_THAT(Load().value(), Optional(Equals(MakeUsedSettings())));
}

struct UnreadableFile
{
    std::string sName;  ///< Name of the test
    std::string sText;  ///< Text of the file
    std::string sCause; ///< Part of the cause for the log
};

static void PrintTo(const UnreadableFile& file, std::ostream* pStream)
{
    *pStream << file.sName;
}

class CUnreadableSettingsFileTest : public CSettingsFileTest,
                                    public testing::WithParamInterface<UnreadableFile>
{
};

TEST_P(CUnreadableSettingsFileTest, shouldTellTheCauseAndLeaveTheFileAsItIs)
{
    WriteFile(GetParam().sText);

    const std::expected<std::optional<Settings>, std::string> loaded = Load();

    ASSERT_FALSE(loaded.has_value());
    EXPECT_THAT(loaded.error(), HasSubstr(GetParam().sCause));
    EXPECT_EQ(ReadText(m_file), GetParam().sText);
    EXPECT_THAT(ListNames(m_programFolder), ElementsAre("settings.json"));
}

/** @brief Get the name of a test from its file. */
static std::string GetName(const testing::TestParamInfo<UnreadableFile>& info)
{
    return info.param.sName;
}

INSTANTIATE_TEST_SUITE_P(Broken, CUnreadableSettingsFileTest,
                         testing::Values(
                             UnreadableFile{"Empty", "", "nothing to read"},
                             UnreadableFile{"Cut", R"({"format": 1, "mode": "dataset", "dataset_fol)", "not JSON"},
                             UnreadableFile{"MoreAfterTheEnd", R"({"format": 1, "mode": "dataset", "dataset_folder": null, "camera_serial": null, "sensitivity": 5}})", "not JSON"},
                             UnreadableFile{"NotUtf8", "{\"format\": 1, \"mode\": \"dataset\", \"dataset_folder\": \"/\xB3\xCA\xC6\xAE\", \"camera_serial\": null, \"sensitivity\": 5}", "not JSON"},
                             UnreadableFile{"NotAnObject", R"(["format", 1])", "format is missing"}),
                         GetName);

INSTANTIATE_TEST_SUITE_P(Missing, CUnreadableSettingsFileTest,
                         testing::Values(
                             UnreadableFile{"Format", R"({"mode": "dataset", "dataset_folder": null, "camera_serial": null, "sensitivity": 5})", "format is missing"},
                             UnreadableFile{"Mode", R"({"format": 1, "dataset_folder": null, "camera_serial": null, "sensitivity": 5})", "mode is missing"},
                             UnreadableFile{"DatasetFolder", R"({"format": 1, "mode": "dataset", "camera_serial": null, "sensitivity": 5})", "dataset_folder is missing"},
                             UnreadableFile{"CameraSerial", R"({"format": 1, "mode": "dataset", "dataset_folder": null, "sensitivity": 5})", "camera_serial is missing"},
                             UnreadableFile{"Sensitivity", R"({"format": 1, "mode": "dataset", "dataset_folder": null, "camera_serial": null})", "sensitivity is missing"}),
                         GetName);

/** @brief Make a file in which only the format may be wrong. */
static UnreadableFile WithFormat(const std::string& sName, const std::string& sValue)
{
    return {sName, R"({"format": )" + sValue + R"(, "mode": "dataset", "dataset_folder": null, "camera_serial": null, "sensitivity": 5})", "format is not 1"};
}

INSTANTIATE_TEST_SUITE_P(Format, CUnreadableSettingsFileTest,
                         testing::Values(WithFormat("Older", "0"), WithFormat("Newer", "2"), WithFormat("Fraction", "1.5"), WithFormat("Text", R"("1")"), WithFormat("Null", "null")),
                         GetName);

/** @brief Make a file in which only the mode is wrong. */
static UnreadableFile WithMode(const std::string& sName, const std::string& sValue)
{
    return {sName, R"({"format": 1, "mode": )" + sValue + R"(, "dataset_folder": null, "camera_serial": null, "sensitivity": 5})", "mode is not dataset or live"};
}

INSTANTIATE_TEST_SUITE_P(Mode, CUnreadableSettingsFileTest,
                         testing::Values(WithMode("Unknown", R"("replay")"), WithMode("OtherCase", R"("Live")"), WithMode("Empty", R"("")"), WithMode("Number", "0"), WithMode("Null", "null")),
                         GetName);

/** @brief Make a file in which only the image folder is wrong. */
static UnreadableFile WithDatasetFolder(const std::string& sName, const std::string& sValue)
{
    return {sName, R"({"format": 1, "mode": "dataset", "dataset_folder": )" + sValue + R"(, "camera_serial": null, "sensitivity": 5})", "dataset_folder is not a full path or null"};
}

INSTANTIATE_TEST_SUITE_P(DatasetFolder, CUnreadableSettingsFileTest,
                         testing::Values(WithDatasetFolder("NotFull", R"("metal_nut/test")"), WithDatasetFolder("Empty", R"("")"), WithDatasetFolder("Number", "5"), WithDatasetFolder("List", R"(["/images"])")),
                         GetName);

/** @brief Make a file in which only the camera is wrong. */
static UnreadableFile WithCameraSerial(const std::string& sName, const std::string& sValue)
{
    return {sName, R"({"format": 1, "mode": "dataset", "dataset_folder": null, "camera_serial": )" + sValue + R"(, "sensitivity": 5})", "camera_serial is not a text or null"};
}

INSTANTIATE_TEST_SUITE_P(CameraSerial, CUnreadableSettingsFileTest,
                         testing::Values(WithCameraSerial("Number", "12"), WithCameraSerial("Boolean", "false")),
                         GetName);

/** @brief Make a file in which only the sensitivity is wrong. */
static UnreadableFile WithSensitivity(const std::string& sName, const std::string& sValue)
{
    return {sName, R"({"format": 1, "mode": "dataset", "dataset_folder": null, "camera_serial": null, "sensitivity": )" + sValue + "}", "sensitivity is not an integer from 1 to 10"};
}

// The large number is 2^32 + 5, which would be 5 if it were cut to 32 bits.
INSTANTIATE_TEST_SUITE_P(Sensitivity, CUnreadableSettingsFileTest,
                         testing::Values(WithSensitivity("TooLow", "0"), WithSensitivity("TooHigh", "11"), WithSensitivity("TooLarge", "4294967301"), WithSensitivity("Fraction", "5.5"), WithSensitivity("Text", R"("5")"), WithSensitivity("Boolean", "true"), WithSensitivity("Null", "null")),
                         GetName);
