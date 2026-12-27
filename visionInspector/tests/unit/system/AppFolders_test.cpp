#include "AppFolders.h"

#include <cstdlib>
#include <optional>
#include <string>

#include <gtest/gtest.h>

class CResolveAppFoldersTest : public testing::Test
{
protected:
    void SetUp() override
    {
        if (const char* const pszHome = std::getenv("HOME"))
        {
            m_oldHome = pszHome;
        }
    }

    void TearDown() override
    {
        if (m_oldHome)
        {
            SetHome(*m_oldHome);
        }
        else
        {
            unsetenv("HOME");
        }
    }

    /** @brief Be a program that was started by the person with this home folder. */
    static void SetHome(const std::string& sHome)
    {
        ASSERT_EQ(setenv("HOME", sHome.c_str(), 1), 0);
    }

private:
    std::optional<std::string> m_oldHome;
};

TEST_F(CResolveAppFoldersTest, shouldFindTheFoldersInTheHomeFolder)
{
    SetHome("/Users/tester");

    const std::optional<AppFolders> folders = ResolveAppFolders();

    ASSERT_TRUE(folders.has_value());
    EXPECT_EQ(folders->program, "/Users/tester/Documents/VisionInspector");
    EXPECT_EQ(folders->results, "/Users/tester/Documents/VisionInspector/results");
    EXPECT_EQ(folders->logs, "/Users/tester/Documents/VisionInspector/logs");
    EXPECT_EQ(folders->captures, "/Users/tester/Pictures/SentechExperiments");
}

TEST_F(CResolveAppFoldersTest, shouldTakeTheNameOfTheHomeFolderAsItIs)
{
    SetHome("/home/검사 담당");

    const std::optional<AppFolders> folders = ResolveAppFolders();

    ASSERT_TRUE(folders.has_value());
    EXPECT_EQ(folders->logs, "/home/검사 담당/Documents/VisionInspector/logs");
    EXPECT_EQ(folders->captures, "/home/검사 담당/Pictures/SentechExperiments");
}

TEST_F(CResolveAppFoldersTest, shouldFindNothingWithoutAHomeFolder)
{
    ASSERT_EQ(unsetenv("HOME"), 0);

    EXPECT_FALSE(ResolveAppFolders().has_value());
}

TEST_F(CResolveAppFoldersTest, shouldFindNothingWhenTheHomeFolderIsNotAFullPath)
{
    for (const std::string sHome : {"", "tester", "./tester", "~"})
    {
        SetHome(sHome);

        EXPECT_FALSE(ResolveAppFolders().has_value()) << '"' << sHome << '"';
    }
}
