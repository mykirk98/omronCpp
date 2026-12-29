#include "Workspace.h"

#include <gtest/gtest.h>

TEST(WorkspaceTest, shouldNameEachWorkspaceAsTheSettingsFileDoes)
{
    EXPECT_EQ(GetWorkspaceName(Workspace::Inspect), "inspect");
    EXPECT_EQ(GetWorkspaceName(Workspace::Camera), "camera");
}
