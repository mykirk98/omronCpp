#include "ImageProcess.h"

#include <algorithm>
#include <cstdint>
#include <span>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "StApiMocks.h"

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

TEST(ImageProcessTest, shouldFailForUnreadableFrame)
{
    testing::NiceMock<CMockStreamBuffer> buffer;
    ON_CALL(buffer, GetIStStreamBufferInfo).WillByDefault([]() -> const IStStreamBufferInfo* { throw RUNTIME_EXCEPTION("the frame is damaged"); });
    const CIStStreamBufferPtr pBuffer{&buffer};

    EXPECT_THROW(CImageProcess::PrintFrameInfo(pBuffer, "5MP_1"), GenICam::GenericException);
}

/**
 * @brief Fixture with an image buffer of the SDK.
 */
class CImageConversionTest : public testing::Test
{
protected:
    /**
     * @brief Create an image whose pixels depend on their position.
     * @param pixelFormat Format of the image
     * @param getValue Function that returns the value for a row and a column
     * @return The image, which lives as long as the fixture
     */
    template <typename Value, typename Function>
    IStImage* CreateImage(EStPixelFormatNamingConvention_t pixelFormat, Function getValue)
    {
        constexpr int WIDTH = 8;
        constexpr int HEIGHT = 6;
        m_pBuffer->CreateBuffer(WIDTH, HEIGHT, pixelFormat);
        const std::span<Value> pixels{static_cast<Value*>(m_pBuffer->GetBufferPtr()), static_cast<size_t>(WIDTH * HEIGHT)};
        for (int iRow = 0; iRow < HEIGHT; ++iRow)
        {
            for (int iColumn = 0; iColumn < WIDTH; ++iColumn)
            {
                pixels[static_cast<size_t>(iRow * WIDTH + iColumn)] = static_cast<Value>(getValue(iRow, iColumn));
            }
        }
        return m_pBuffer->GetIStImage();
    }

    CStApiAutoInit m_stApi;
    CIStImageBufferPtr m_pBuffer{CreateIStImageBuffer()};
};

TEST_F(CImageConversionTest, shouldCopyMonochromePixels)
{
    const cv::Mat mat = CImageProcess::ConvertToMat(CreateImage<uint8_t>(StPFNC_Mono8, [](int iRow, int iColumn) { return iRow * 10 + iColumn; }));

    ASSERT_EQ(mat.type(), CV_8UC1);
    ASSERT_EQ(mat.size(), cv::Size(8, 6));
    EXPECT_EQ(mat.at<uint8_t>(0, 7), 7);
    EXPECT_EQ(mat.at<uint8_t>(5, 3), 53);
}

TEST_F(CImageConversionTest, shouldKeepAllBitsOfDeepPixels)
{
    const cv::Mat mat = CImageProcess::ConvertToMat(CreateImage<uint16_t>(StPFNC_Mono12, [](int iRow, int iColumn) { return iRow * 500 + iColumn; }));

    ASSERT_EQ(mat.type(), CV_16UC1);
    EXPECT_EQ(mat.at<uint16_t>(5, 7), 2507);
}

TEST_F(CImageConversionTest, shouldReturnEmptyImageForOtherFormats)
{
    m_pBuffer->CreateBuffer(8, 6, StPFNC_BGR8);

    EXPECT_TRUE(CImageProcess::ConvertToMat(m_pBuffer->GetIStImage()).empty());
}

/**
 * @brief Color filter with the position of its red pixel in each block of 2 by 2.
 */
struct BayerPattern
{
    EStPixelFormatNamingConvention_t pixelFormat; ///< Format of the raw image
    int iRedRow;                                  ///< Row of the red pixel, 0 or 1
    int iRedColumn;                               ///< Column of the red pixel, 0 or 1
};

class CBayerConversionTest : public CImageConversionTest, public testing::WithParamInterface<BayerPattern>
{
};

TEST_P(CBayerConversionTest, shouldShowRedSceneAsRed)
{
    const BayerPattern pattern = GetParam();
    const auto getValue = [&](int iRow, int iColumn) { return iRow % 2 == pattern.iRedRow && iColumn % 2 == pattern.iRedColumn ? 200 : 0; };

    const cv::Mat mat = CImageProcess::ConvertToMat(CreateImage<uint8_t>(pattern.pixelFormat, getValue));

    ASSERT_EQ(mat.type(), CV_8UC3);
    EXPECT_EQ(mat.at<cv::Vec3b>(3, 3), cv::Vec3b(0, 0, 200)); // OpenCV stores blue, green, red
}

INSTANTIATE_TEST_SUITE_P(AllPatterns, CBayerConversionTest, testing::Values(BayerPattern{StPFNC_BayerRG8, 0, 0}, BayerPattern{StPFNC_BayerGR8, 0, 1}, BayerPattern{StPFNC_BayerGB8, 1, 0}, BayerPattern{StPFNC_BayerBG8, 1, 1}));
