#include "ImageSaverThreadPool.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <StApi_IP.h>
#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeCamera.h"
#include "GigECamera.h"

using testing::Each;

/**
 * @brief Fixture with a simulated camera whose frames are saved in a temporary folder.
 */
class CImageSaverThreadPoolTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_camera.SetFrameQueue(m_pFrameQueue);
        ASSERT_TRUE(m_camera.Initialize(m_device.GetInterface(), 0));
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    /**
     * @brief Read the image that was saved for a frame.
     * @param frameID Number of the frame
     * @return All bytes of the image
     */
    std::vector<uint8_t> LoadPixels(uint64_t frameID) const
    {
        const std::filesystem::path file = m_folder / m_known.sName / (m_known.sSerialNumber + "-" + std::to_string(frameID) + ".bmp");
        const CIStImageBufferPtr pImage(CreateIStImageBuffer());
        const CIStStillImageFilerPtr pFiler(CreateIStFiler(StFilerType_StillImage));
        pFiler->Load(pImage, file.c_str());
        return GetPixels(*pImage->GetIStImage());
    }

    const std::filesystem::path m_folder{std::filesystem::path{testing::TempDir()} / "ImageSaverThreadPoolTest"};
    const std::shared_ptr<CLogger> m_pLogger{std::make_shared<CLogger>()};
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    CGigECamera m_camera{"", m_pLogger};
};

TEST_F(CImageSaverThreadPoolTest, shouldSaveEachFrameUnderItsNumber)
{
    m_device.DeliverImage(1, StPFNC_Mono8);
    m_device.DeliverImage(2, StPFNC_Mono8);

    CImageSaverThreadPool saver{2, m_folder.string(), m_pFrameQueue, m_pLogger};
    saver.Start();
    saver.Stop();

    EXPECT_THAT(LoadPixels(1), Each(1));
    EXPECT_THAT(LoadPixels(2), Each(2));
}
