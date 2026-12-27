#include "ImageSaverThreadPool.h"

#include <memory>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeCamera.h"
#include "GigECamera.h"
#include "ImageFolder.h"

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

    const std::shared_ptr<CLogger> m_pLogger{std::make_shared<CLogger>()};
    const KnownCamera m_known{GetKnownCamera()};
    const CImageFolder m_folder{m_known};
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    CGigECamera m_camera{"", m_pLogger};
};

TEST_F(CImageSaverThreadPoolTest, shouldSaveEachFrameUnderItsNumber)
{
    m_device.DeliverImage(1, StPFNC_Mono8);
    m_device.DeliverImage(2, StPFNC_Mono8);

    CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_pLogger};
    saver.Start();
    saver.Stop();

    EXPECT_THAT(m_folder.LoadPixels(1), Each(1));
    EXPECT_THAT(m_folder.LoadPixels(2), Each(2));
}

TEST_F(CImageSaverThreadPoolTest, shouldStillSaveAfterSecondStart)
{
    CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_pLogger};
    saver.Start();
    saver.Start();
    m_device.DeliverImage(1, StPFNC_Mono8);
    saver.Stop();

    EXPECT_THAT(m_folder.LoadPixels(1), Each(1));
}

TEST_F(CImageSaverThreadPoolTest, shouldKeepWaitingFramesWhenNotStarted)
{
    m_device.DeliverImage(1, StPFNC_Mono8);

    CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_pLogger};
    saver.Stop();

    EXPECT_EQ(m_pFrameQueue->Size(), 1U);
}
