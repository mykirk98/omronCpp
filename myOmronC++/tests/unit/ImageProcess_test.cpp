#include "ImageProcess.h"

#include <gtest/gtest.h>

TEST(ImageProcessTest, shouldSaveImageInFolderOfItsCamera)
{
    const GenICam::gcstring savePath = CImageProcess::SetSavePath("/images/", "5MP_1", "25C7667", 12);

    EXPECT_STREQ(savePath.c_str(), "/images/5MP_1/25C7667-12");
}

TEST(ImageProcessTest, shouldAcceptBaseFolderWithoutTrailingSlash)
{
    const GenICam::gcstring savePath = CImageProcess::SetSavePath("/images", "5MP_1", "25C7667", 12);

    EXPECT_STREQ(savePath.c_str(), "/images/5MP_1/25C7667-12");
}
