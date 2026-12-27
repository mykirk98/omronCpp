#include "HomePath.h"

#include <string>

#include <gtest/gtest.h>

TEST(HomePathTest, shouldExpandTildeFollowedBySlash)
{
    const std::string sExpanded = path::ExpandHome("~/Pictures/SentechExperiments/", "/Users/tester");

    EXPECT_EQ(sExpanded, "/Users/tester/Pictures/SentechExperiments/");
}

TEST(HomePathTest, shouldExpandTildeAlone)
{
    const std::string sExpanded = path::ExpandHome("~", "/Users/tester");

    EXPECT_EQ(sExpanded, "/Users/tester");
}

TEST(HomePathTest, shouldKeepAbsolutePath)
{
    const std::string sExpanded = path::ExpandHome("/var/data/images/", "/Users/tester");

    EXPECT_EQ(sExpanded, "/var/data/images/");
}

TEST(HomePathTest, shouldKeepTildeThatIsNotLeading)
{
    const std::string sExpanded = path::ExpandHome("data/~/images/", "/Users/tester");

    EXPECT_EQ(sExpanded, "data/~/images/");
}

TEST(HomePathTest, shouldKeepHomeOfAnotherUser)
{
    const std::string sExpanded = path::ExpandHome("~other/images/", "/Users/tester");

    EXPECT_EQ(sExpanded, "~other/images/");
}
