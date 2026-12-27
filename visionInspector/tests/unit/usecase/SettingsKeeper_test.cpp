#include "SettingsKeeper.h"

#include <expected>
#include <optional>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "FakeSettingsRepository.h"
#include "Mode.h"
#include "Sensitivity.h"
#include "Settings.h"

using testing::ElementsAre;
using testing::FieldsAre;
using testing::IsEmpty;

static CSensitivity MakeSensitivity(int iLevel)
{
    return CSensitivity::FromLevel(iLevel).value();
}

/** @brief Make what the program starts with when it was never used before. */
static Settings MakeInitialSettings()
{
    return Settings{.mode = Mode::Dataset, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = MakeSensitivity(5)};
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

class CSettingsKeeperTest : public testing::Test
{
protected:
    CFakeSettingsRepository m_repository;
    CFakeLogger m_logger;
    CSettingsKeeper m_keeper{m_repository, m_logger};
};

TEST_F(CSettingsKeeperTest, shouldHaveTheInitialSettingsWhenNoneWereSaved)
{
    EXPECT_TRUE(m_keeper.Load());

    EXPECT_THAT(m_keeper.Get(), Equals(MakeInitialSettings()));
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSettingsKeeperTest, shouldTakeOverTheSavedSettings)
{
    m_repository.SetLoadResult(MakeUsedSettings());

    EXPECT_TRUE(m_keeper.Load());

    EXPECT_THAT(m_keeper.Get(), Equals(MakeUsedSettings()));
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSettingsKeeperTest, shouldSaveAllSettingsAtEveryChange)
{
    Settings afterMode = MakeInitialSettings();
    afterMode.mode = Mode::Live;
    Settings afterFolder = afterMode;
    afterFolder.datasetFolder = "/images/metal_nut";
    Settings afterCamera = afterFolder;
    afterCamera.cameraSerial = "SERIAL_A";
    Settings afterSensitivity = afterCamera;
    afterSensitivity.sensitivity = MakeSensitivity(8);

    m_keeper.SetMode(Mode::Live);
    m_keeper.SetDatasetFolder("/images/metal_nut");
    m_keeper.SetCameraSerial("SERIAL_A");
    m_keeper.SetSensitivity(MakeSensitivity(8));

    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(Equals(afterMode), Equals(afterFolder), Equals(afterCamera), Equals(afterSensitivity)));
    EXPECT_THAT(m_keeper.Get(), Equals(afterSensitivity));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CSettingsKeeperTest, shouldSaveThatNoFolderIsSelectedAnyMore)
{
    m_repository.SetLoadResult(MakeUsedSettings());
    ASSERT_TRUE(m_keeper.Load());
    Settings withoutFolder = MakeUsedSettings();
    withoutFolder.datasetFolder.reset();

    m_keeper.SetDatasetFolder(std::nullopt);

    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(Equals(withoutFolder)));
    EXPECT_THAT(m_keeper.Get(), Equals(withoutFolder));
}

TEST_F(CSettingsKeeperTest, shouldNotSaveWhenTheValueIsTheSame)
{
    m_repository.SetLoadResult(MakeUsedSettings());
    ASSERT_TRUE(m_keeper.Load());

    m_keeper.SetMode(Mode::Live);
    m_keeper.SetDatasetFolder("/images/metal_nut");
    m_keeper.SetCameraSerial("SERIAL_A");
    m_keeper.SetSensitivity(MakeSensitivity(8));

    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_keeper.Get(), Equals(MakeUsedSettings()));
}

TEST_F(CSettingsKeeperTest, shouldUseTheChangedValuesWhenTheyCannotBeSaved)
{
    m_repository.SetSaveResult(std::unexpected{"disk full"});

    m_keeper.SetMode(Mode::Live);
    m_keeper.SetDatasetFolder("/images/metal_nut");
    m_keeper.SetCameraSerial("SERIAL_A");
    m_keeper.SetSensitivity(MakeSensitivity(8));

    EXPECT_THAT(m_keeper.Get(), Equals(MakeUsedSettings()));
    // One line for each of the four changes.
    const std::string sLine = R"([warning] settings_not_saved cause="disk full")";
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(sLine, sLine, sLine, sLine));
}

TEST_F(CSettingsKeeperTest, shouldSaveAnUnsavedValueAlongWithTheNextChange)
{
    m_repository.SetSaveResult(std::unexpected{"disk full"});
    m_keeper.SetDatasetFolder("/images/metal_nut");
    m_repository.SetSaveResult({});
    m_keeper.SetSensitivity(MakeSensitivity(8));

    CSettingsKeeper nextStart{m_repository, m_logger};
    EXPECT_TRUE(nextStart.Load());

    Settings expected = MakeInitialSettings();
    expected.datasetFolder = "/images/metal_nut";
    expected.sensitivity = MakeSensitivity(8);
    EXPECT_THAT(nextStart.Get(), Equals(expected));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] settings_not_saved cause="disk full")"));
}

TEST_F(CSettingsKeeperTest, shouldHaveTheInitialSettingsWhenTheSavedOnesCannotBeRead)
{
    m_repository.SetLoadResult(std::unexpected{"not json"});

    EXPECT_FALSE(m_keeper.Load());

    EXPECT_THAT(m_keeper.Get(), Equals(MakeInitialSettings()));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] settings_unreadable cause="not json")"));
    // The unreadable file stays as it is until something changes.
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
}

TEST_F(CSettingsKeeperTest, shouldSaveTheNextChangeAfterTheSavedSettingsCouldNotBeRead)
{
    m_repository.SetLoadResult(std::unexpected{"not json"});
    ASSERT_FALSE(m_keeper.Load());
    Settings expected = MakeInitialSettings();
    expected.mode = Mode::Live;

    m_keeper.SetMode(Mode::Live);

    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(Equals(expected)));
}

TEST_F(CSettingsKeeperTest, shouldDropEarlierValuesWhenThereAreNoneToRead)
{
    m_keeper.SetMode(Mode::Live);
    m_repository.SetLoadResult(std::nullopt);
    EXPECT_TRUE(m_keeper.Load());
    EXPECT_THAT(m_keeper.Get(), Equals(MakeInitialSettings()));

    m_keeper.SetMode(Mode::Live);
    m_repository.SetLoadResult(std::unexpected{"not json"});
    EXPECT_FALSE(m_keeper.Load());
    EXPECT_THAT(m_keeper.Get(), Equals(MakeInitialSettings()));
}
