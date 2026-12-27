#include "FileNames.h"

#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include "LocalTime.h"
#include "TempFolder.h"

TEST(FormatTimeName, shouldJoinTheDateAndTheTime)
{
    EXPECT_EQ(files::FormatTimeName(LocalTime{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 13, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540}), "2026-12-27_13-03-26");
}

TEST(FormatTimeName, shouldGiveEveryNumberItsFullWidth)
{
    EXPECT_EQ(files::FormatTimeName(LocalTime{.iYear = 2027, .iMonth = 1, .iDay = 2, .iHour = 0, .iMinute = 4, .iSecond = 5}), "2027-01-02_00-04-05");
}

class CFindFreePathTest : public testing::Test
{
protected:
    void MakeFile(const std::string& sName) const
    {
        std::ofstream{m_folder / sName} << "a file";
        ASSERT_TRUE(std::filesystem::exists(m_folder / sName));
    }

    const CTempFolder m_tempFolder;
    const std::filesystem::path m_folder = m_tempFolder.GetPath();
};

TEST_F(CFindFreePathTest, shouldKeepTheNameWhenItIsFree)
{
    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results.csv");
}

TEST_F(CFindFreePathTest, shouldNumberTheNameFromTwoWhenItIsTaken)
{
    MakeFile("results.csv");
    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results-2.csv");

    MakeFile("results-2.csv");
    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results-3.csv");
}

TEST_F(CFindFreePathTest, shouldTakeTheFirstFreeNumber)
{
    MakeFile("results.csv");
    MakeFile("results-3.csv");

    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results-2.csv");
}

TEST_F(CFindFreePathTest, shouldNotCountOtherNames)
{
    MakeFile("results");
    MakeFile("results.bmp");
    MakeFile("results-2.csv");

    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results.csv");
}

TEST_F(CFindFreePathTest, shouldFindAFreeNameForAFolder)
{
    ASSERT_TRUE(std::filesystem::create_directory(m_folder / "2026-12-27_13-03-26"));

    EXPECT_EQ(files::FindFreePath(m_folder, "2026-12-27_13-03-26", ""), m_folder / "2026-12-27_13-03-26-2");
}

TEST_F(CFindFreePathTest, shouldNotTakeTheNameOfALinkThatLeadsNowhere)
{
    std::filesystem::create_symlink(m_folder / "missing", m_folder / "results.csv");

    EXPECT_EQ(files::FindFreePath(m_folder, "results", ".csv"), m_folder / "results-2.csv");
}

TEST_F(CFindFreePathTest, shouldKeepTheNameInAFolderThatDoesNotExist)
{
    EXPECT_EQ(files::FindFreePath(m_folder / "results", "results", ".csv"), m_folder / "results" / "results.csv");

    EXPECT_FALSE(std::filesystem::exists(m_folder / "results"));
}
