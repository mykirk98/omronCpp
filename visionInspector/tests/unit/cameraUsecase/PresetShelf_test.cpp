#include "PresetShelf.h"

#include <expected>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraPreset.h"
#include "FakePresetRepository.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::Pointee;
using testing::UnorderedElementsAre;

static CCameraPreset MakePreset(const std::string& sModel, const std::string& sName, double exposureMs)
{
    return CCameraPreset::Create({.sModel = sModel,
                                  .sName = sName,
                                  .exposureMs = exposureMs,
                                  .gainDb = 0.0,
                                  .iFramesPerSecond = 3,
                                  .balance = PresetBalance{.red = 24.0, .blue = 94.0},
                                  .savedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 11, .iUtcOffsetMinutes = 540}})
        .value();
}

class CPresetShelfTest : public testing::Test
{
protected:
    const CCameraPreset m_nut = MakePreset("MODEL-12", "metal nut", 9.5);
    const CCameraPreset m_cable = MakePreset("MODEL-12", "cable", 20.0);
    CFakePresetRepository m_repository;
    CPresetShelf m_shelf{m_repository};
};

TEST_F(CPresetShelfTest, shouldHaveNoPresetsWhenNoneWereSaved)
{
    EXPECT_TRUE(m_shelf.Load().has_value());

    EXPECT_THAT(m_shelf.GetAll(), IsEmpty());
}

TEST_F(CPresetShelfTest, shouldTakeOverTheSavedPresets)
{
    m_repository.SetLoadResult(std::vector{m_nut, m_cable});

    EXPECT_TRUE(m_shelf.Load().has_value());

    EXPECT_THAT(m_shelf.GetAll(), UnorderedElementsAre(m_nut, m_cable));
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
}

TEST_F(CPresetShelfTest, shouldHaveNoPresetsWhenTheSavedOnesCannotBeRead)
{
    m_repository.SetLoadResult(std::vector{m_nut});
    ASSERT_TRUE(m_shelf.Load().has_value());
    m_repository.SetLoadResult(std::unexpected{"not json"});

    const std::expected<void, std::string> loaded = m_shelf.Load();

    ASSERT_FALSE(loaded.has_value());
    EXPECT_EQ(loaded.error(), "not json");
    EXPECT_THAT(m_shelf.GetAll(), IsEmpty());
    // The unreadable file stays as it is until a preset is saved.
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
}

TEST_F(CPresetShelfTest, shouldFindAPresetByItsModelAndName)
{
    const CCameraPreset otherModel = MakePreset("MODEL-5", "metal nut", 30.0);
    m_repository.SetLoadResult(std::vector{m_cable, otherModel, m_nut});
    ASSERT_TRUE(m_shelf.Load().has_value());

    EXPECT_THAT(m_shelf.Find("MODEL-12", "metal nut"), Pointee(m_nut));
    EXPECT_THAT(m_shelf.Find("MODEL-5", "metal nut"), Pointee(otherModel));
}

TEST_F(CPresetShelfTest, shouldFindNothingWithoutBothTheModelAndTheName)
{
    m_repository.SetLoadResult(std::vector{m_nut, MakePreset("MODEL-5", "cable", 30.0)});
    ASSERT_TRUE(m_shelf.Load().has_value());

    EXPECT_EQ(m_shelf.Find("MODEL-12", "cable"), nullptr);
    EXPECT_EQ(m_shelf.Find("MODEL-5", "metal nut"), nullptr);
}

TEST_F(CPresetShelfTest, shouldSaveANewPresetAlongWithTheOthers)
{
    m_repository.SetLoadResult(std::vector{m_nut});
    ASSERT_TRUE(m_shelf.Load().has_value());

    EXPECT_TRUE(m_shelf.Save(m_cable).has_value());

    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(UnorderedElementsAre(m_nut, m_cable)));
    EXPECT_THAT(m_shelf.GetAll(), UnorderedElementsAre(m_nut, m_cable));
}

TEST_F(CPresetShelfTest, shouldReplaceThePresetWithTheSameModelAndName)
{
    m_repository.SetLoadResult(std::vector{m_nut, m_cable});
    ASSERT_TRUE(m_shelf.Load().has_value());
    const CCameraPreset brighterNut = MakePreset("MODEL-12", "metal nut", 15.0);

    EXPECT_TRUE(m_shelf.Save(brighterNut).has_value());

    EXPECT_THAT(m_repository.GetSaves(), ElementsAre(UnorderedElementsAre(brighterNut, m_cable)));
    EXPECT_THAT(m_shelf.GetAll(), UnorderedElementsAre(brighterNut, m_cable));
}

TEST_F(CPresetShelfTest, shouldKeepThePresetOfAnotherModelWithTheSameName)
{
    m_repository.SetLoadResult(std::vector{m_nut});
    ASSERT_TRUE(m_shelf.Load().has_value());
    const CCameraPreset otherModel = MakePreset("MODEL-5", "metal nut", 30.0);

    EXPECT_TRUE(m_shelf.Save(otherModel).has_value());

    EXPECT_THAT(m_shelf.GetAll(), UnorderedElementsAre(m_nut, otherModel));
}

TEST_F(CPresetShelfTest, shouldKeepThePresetsBeforeWhenSavingFails)
{
    m_repository.SetLoadResult(std::vector{m_nut});
    ASSERT_TRUE(m_shelf.Load().has_value());
    m_repository.SetSaveResult(std::unexpected{"disk full"});

    for (const CCameraPreset& preset : {MakePreset("MODEL-12", "metal nut", 15.0), m_cable})
    {
        const std::expected<void, std::string> saved = m_shelf.Save(preset);

        ASSERT_FALSE(saved.has_value());
        EXPECT_EQ(saved.error(), "disk full");
        EXPECT_THAT(m_shelf.GetAll(), ElementsAre(m_nut));
    }
}

TEST_F(CPresetShelfTest, shouldSaveAPresetAfterTheSavedOnesCouldNotBeRead)
{
    m_repository.SetLoadResult(std::unexpected{"not json"});
    ASSERT_FALSE(m_shelf.Load().has_value());

    EXPECT_TRUE(m_shelf.Save(m_nut).has_value());

    CPresetShelf nextStart{m_repository};
    ASSERT_TRUE(nextStart.Load().has_value());
    EXPECT_THAT(nextStart.GetAll(), ElementsAre(m_nut));
}
