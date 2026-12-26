#include "GigECamera.h"

#include <chrono>
#include <cstdint>
#include <memory>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeCamera.h"
#include "ThreadSafeQueue.h"

using testing::Each;

/**
 * @brief Fixture with a camera that is connected to a simulated device.
 */
class CGigECameraTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_camera.SetFrameQueue(m_pFrameQueue);
        m_camera.SetCVMatQueue(m_pImageQueue);
        ASSERT_TRUE(m_camera.Initialize(m_device.GetInterface(), 0));
    }

    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_device{m_known.sSerialNumber, m_known.sHostAddress};
    std::shared_ptr<CThreadSafeQueue<FrameData>> m_pFrameQueue{std::make_shared<CThreadSafeQueue<FrameData>>()};
    std::shared_ptr<CThreadSafeQueue<cv::Mat>> m_pImageQueue{std::make_shared<CThreadSafeQueue<cv::Mat>>()};
    CGigECamera m_camera{"", std::make_shared<CLogger>()};
};

TEST_F(CGigECameraTest, shouldIdentifyConnectedCamera)
{
    EXPECT_EQ(m_camera.GetSerialNumber(), m_known.sSerialNumber);
    EXPECT_EQ(m_camera.GetUserDefinedName(), m_known.sName);
    EXPECT_EQ(m_device.GetSetting(GEV_DEVICE_IP_ADDRESS), m_known.sAddress);
}

TEST_F(CGigECameraTest, shouldCaptureOnlyWhenTriggered)
{
    EXPECT_EQ(m_device.GetSetting(TRIGGER_SELECTOR), TRIGGER_SELECTOR_FRAME_START);
    EXPECT_EQ(m_device.GetSetting(TRIGGER_MODE), TRIGGER_MODE_ON);
    EXPECT_EQ(m_device.GetSetting(TRIGGER_SOURCE), TRIGGER_SOURCE_SOFTWARE);
    EXPECT_FALSE(m_device.IsExecuted(TRIGGER_SOFTWARE));

    m_camera.ExecuteTrigger();

    EXPECT_TRUE(m_device.IsExecuted(TRIGGER_SOFTWARE));
}

TEST_F(CGigECameraTest, shouldQueueReceivedFrame)
{
    m_device.DeliverImage(7, StApi::StPFNC_Mono8);

    FrameData frame;
    ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
    EXPECT_NE(frame.pImage, nullptr);
    EXPECT_EQ(frame.frameID, 7U);
    EXPECT_EQ(frame.sSerialNumber, m_known.sSerialNumber);
    EXPECT_EQ(frame.sCameraName, m_known.sName);
    EXPECT_TRUE(frame.bMono);
}

TEST_F(CGigECameraTest, shouldKeepPixelsOfEachFrame)
{
    m_device.DeliverImage(1, StApi::StPFNC_Mono8);
    m_device.DeliverImage(2, StApi::StPFNC_Mono8);

    for (const uint64_t frameID : {1, 2})
    {
        FrameData frame;
        ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
        EXPECT_EQ(frame.frameID, frameID);
        EXPECT_THAT(GetPixels(*frame.pImage->GetIStImage()), Each(frameID));
    }
}

TEST_F(CGigECameraTest, shouldMarkColorFrame)
{
    m_device.DeliverImage(1, StApi::StPFNC_BayerRG8);

    FrameData frame;
    ASSERT_TRUE(m_pFrameQueue->PopWithTimeout(frame, std::chrono::milliseconds(0)));
    EXPECT_FALSE(frame.bMono);
}

TEST_F(CGigECameraTest, shouldQueueConvertedImage)
{
    m_device.DeliverImage(1, StApi::StPFNC_BayerRG8);

    cv::Mat image;
    ASSERT_TRUE(m_pImageQueue->PopWithTimeout(image, std::chrono::milliseconds(0)));
    EXPECT_EQ(image.type(), CV_8UC3);
}

TEST_F(CGigECameraTest, shouldIgnoreBufferWithoutImage)
{
    m_device.DeliverEmptyBuffer();

    EXPECT_TRUE(m_pFrameQueue->IsEmpty());
    EXPECT_TRUE(m_pImageQueue->IsEmpty());
}

TEST_F(CGigECameraTest, shouldGiveBufferBackAfterEachEvent)
{
    m_device.DeliverImage(1, StApi::StPFNC_Mono8);
    EXPECT_EQ(m_device.GetBuffersInUse(), 0);

    m_device.DeliverEmptyBuffer();
    EXPECT_EQ(m_device.GetBuffersInUse(), 0);
}

TEST(GigECameraWithoutQueuesTest, shouldReceiveImage)
{
    const KnownCamera known = GetKnownCamera();
    CFakeCamera device{known.sSerialNumber, known.sHostAddress};
    CGigECamera camera{"", std::make_shared<CLogger>()};
    ASSERT_TRUE(camera.Initialize(device.GetInterface(), 0));

    device.DeliverImage(1, StApi::StPFNC_Mono8);

    EXPECT_EQ(device.GetBuffersInUse(), 0);
}
