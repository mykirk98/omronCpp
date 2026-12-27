#include "Mode.h"

#include <gtest/gtest.h>

TEST(ModeTest, shouldNameEachModeAsTheSettingsFileDoes)
{
    EXPECT_EQ(GetModeName(Mode::Dataset), "dataset");
    EXPECT_EQ(GetModeName(Mode::Live), "live");
}
