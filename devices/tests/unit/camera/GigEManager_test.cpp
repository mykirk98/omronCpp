#include "GigEManager.h"

#include <cstdint>
#include <filesystem>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "ImageFolder.h"

using testing::Each;
using testing::HasSubstr;

/**
 * @brief Fixture with a manager that finds one simulated camera.
 */
class CGigEManagerTest : public testing::Test
{
protected:
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeSystem m_system{m_camera};
    const CImageFolder m_folder{m_known};
    CGigEManager m_manager{m_folder.GetPath().string()};
};

TEST_F(CGigEManagerTest, shouldSaveCapturedImage)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_manager.StopAll();

    EXPECT_THAT(m_folder.LoadPixels(1), Each(1));
}

TEST_F(CGigEManagerTest, shouldSaveEveryCapturedImage)
{
    constexpr uint64_t FRAME_COUNT = 100;
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    for (uint64_t frameID = 1; frameID <= FRAME_COUNT; ++frameID)
    {
        m_camera.DeliverImage(frameID, StApi::StPFNC_Mono8);
    }
    m_manager.StopAll();

    for (uint64_t frameID = 1; frameID <= FRAME_COUNT; ++frameID)
    {
        EXPECT_TRUE(std::filesystem::exists(m_folder.GetFile(frameID))) << "frame " << frameID;
    }
}

TEST_F(CGigEManagerTest, shouldTriggerCameraByName)
{
    ASSERT_TRUE(m_manager.Initialize());

    m_manager.TriggerSingle("unknown");
    EXPECT_FALSE(m_camera.IsExecuted(TRIGGER_SOFTWARE));

    m_manager.TriggerSingle(m_known.sName);
    EXPECT_TRUE(m_camera.IsExecuted(TRIGGER_SOFTWARE));
}

TEST_F(CGigEManagerTest, shouldReportMissingCamera)
{
    m_camera.SetPluggedIn(false);

    EXPECT_FALSE(m_manager.Initialize());
}

TEST_F(CGigEManagerTest, shouldFindCameraThatIsPluggedInLater)
{
    m_camera.SetPluggedIn(false);
    ASSERT_FALSE(m_manager.Initialize());

    m_camera.SetPluggedIn(true);

    EXPECT_TRUE(m_manager.Initialize());
}

TEST_F(CGigEManagerTest, shouldSaveImagesAfterRestart)
{
    ASSERT_TRUE(m_manager.Initialize());
    for (const uint64_t frameID : {1, 2})
    {
        m_manager.StartAll();
        m_camera.DeliverImage(frameID, StApi::StPFNC_Mono8);
        m_manager.StopAll();

        EXPECT_THAT(m_folder.LoadPixels(frameID), Each(frameID));
    }
}

TEST_F(CGigEManagerTest, shouldLogAfterRestart)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_manager.StopAll();

    const CCapturedLog log;
    m_manager.StartAll();
    m_manager.StopAll();

    EXPECT_THAT(log.GetText(), HasSubstr("All cameras started"));
}

TEST_F(CGigEManagerTest, shouldReconnectWhenInitializedWhileCapturing)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();

    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_manager.StopAll();

    EXPECT_THAT(m_folder.LoadPixels(1), Each(1));
}

TEST_F(CGigEManagerTest, shouldIgnoreSecondStart)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_manager.StartAll();

    EXPECT_EQ(m_camera.GetStartCount(), 1);
}
