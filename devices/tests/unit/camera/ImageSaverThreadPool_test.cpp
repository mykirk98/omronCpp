#include "ImageSaverThreadPool.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CapturedLog.h"
#include "FakeCamera.h"
#include "GigECamera.h"
#include "ImageFolder.h"

using testing::AllOf;
using testing::Contains;
using testing::ContainsRegex;
using testing::Each;
using testing::HasSubstr;
using testing::Not;
using testing::StartsWith;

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

    /**
     * @brief Save the frames that wait in the queue.
     * @return Every line that was logged
     */
    std::vector<std::string> SaveWaitingFrames()
    {
        CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_log.GetLogger()};
        saver.Start();
        saver.Stop();
        return m_log.GetLines();
    }

    /**
     * @brief Get the file that belongs to a frame.
     * @param frameID Number of the frame
     * @return Path of the file, which exists once the frame is saved
     */
    std::filesystem::path GetFile(uint64_t frameID) const
    {
        return GetImageFile(m_folder.GetPath(), m_known, frameID);
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    const CImageFolder m_folder;
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    CGigECamera m_camera{"", m_log.GetLogger()};
};

TEST_F(CImageSaverThreadPoolTest, shouldSaveEachFrameUnderItsNumber)
{
    m_device.DeliverImage(1, StPFNC_Mono8);
    m_device.DeliverImage(2, StPFNC_Mono8);

    SaveWaitingFrames();

    EXPECT_THAT(LoadPixels(GetFile(1)), Each(1));
    EXPECT_THAT(LoadPixels(GetFile(2)), Each(2));
}

TEST_F(CImageSaverThreadPoolTest, shouldReportImageThatCannotBeSaved)
{
    std::filesystem::create_directories(GetFile(1)); // a folder is in the way of the file
    m_device.DeliverImage(1, StPFNC_Mono8);
    m_device.DeliverImage(2, StPFNC_Mono8);

    const std::vector<std::string> lines = SaveWaitingFrames();

    EXPECT_THAT(lines, Contains(AllOf(StartsWith("[error] "), HasSubstr("Failed to save " + GetFile(1).string()))).Times(1));
    EXPECT_THAT(lines, Not(Contains(HasSubstr("Saved: " + GetFile(1).string()))));
    EXPECT_THAT(lines, Contains(AllOf(StartsWith("[debug] "), HasSubstr("Saved: " + GetFile(2).string()))));
}

TEST_F(CImageSaverThreadPoolTest, shouldReportImageThatCannotBeConverted)
{
    m_device.DeliverImage(1, StPFNC_CJpeg); // the bytes of the simulated image are not a JPEG file

    const std::vector<std::string> lines = SaveWaitingFrames();

    EXPECT_THAT(lines, Contains(ContainsRegex("Failed to save .*jpeg")));
    EXPECT_THAT(lines, Not(Contains(HasSubstr("Saved"))));
}

TEST_F(CImageSaverThreadPoolTest, shouldStillSaveAfterSecondStart)
{
    CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_log.GetLogger()};
    saver.Start();
    saver.Start();
    m_device.DeliverImage(1, StPFNC_Mono8);
    saver.Stop();

    EXPECT_THAT(LoadPixels(GetFile(1)), Each(1));
}

TEST_F(CImageSaverThreadPoolTest, shouldKeepWaitingFramesWhenNotStarted)
{
    m_device.DeliverImage(1, StPFNC_Mono8);

    CImageSaverThreadPool saver{2, m_folder.GetPath().string(), m_pFrameQueue, m_log.GetLogger()};
    saver.Stop();

    EXPECT_EQ(m_pFrameQueue->Size(), 1U);
}
