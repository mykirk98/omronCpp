#include "CameraDescriptor.h"

#include <gtest/gtest.h>

TEST(CameraDescriptorTest, shouldBeNamedAsInTheCameraTable)
{
    EXPECT_EQ(GetCameraName({.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_2"}), "12MP_2");
}

TEST(CameraDescriptorTest, shouldBeNamedByModelAndSerialNumberWhenItIsNotInTheCameraTable)
{
    EXPECT_EQ(GetCameraName({.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = ""}), "MODEL-12 (SERIAL1)");
}
