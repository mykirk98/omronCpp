#include "GigEManager.h"

#include <cstdint>
#include <filesystem>

#include <StApi_TL.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "GigECamera.h"
#include "ImageFolder.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::Not;
using testing::StartsWith;

/**
 * @brief Fixture with a manager that finds one simulated camera.
 */
class CGigEManagerTest : public testing::Test
{
protected:
    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeSystem m_system{m_camera};
    const CImageFolder m_folder{m_known};
    CGigEManager m_manager{m_folder.GetPath().string(), m_log.GetLogger()};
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

TEST_F(CGigEManagerTest, shouldWarnAboutTriggerForMissingCamera)
{
    m_manager.TriggerSingle("unknown");
    m_manager.TriggerSingle(0);

    EXPECT_THAT(m_log.GetLines(), ElementsAre("[warning] [GigEManager] Camera not found: unknown", "[warning] [GigEManager] Invalid worker index: 0"));
}

TEST_F(CGigEManagerTest, shouldReportMissingCamera)
{
    m_camera.SetPluggedIn(false);

    EXPECT_FALSE(m_manager.Initialize());
}

TEST_F(CGigEManagerTest, shouldLogCauseOfFailedConnectionOnce)
{
    CGigECamera otherProgram{"", m_log.GetLogger()};
    ASSERT_TRUE(otherProgram.Initialize(m_camera.GetInterface(), 0));

    EXPECT_FALSE(m_manager.Initialize());

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("only one connection")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Contains(StartsWith("[error] [GigEManager] Failed to initialize camera \"" + m_known.sName + "\" (interface 0, device 0): ")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Not(Contains(StartsWith("[warning] "))));
}

TEST_F(CGigEManagerTest, shouldLogCauseOfFailedStartOnce)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_camera.RefuseToStart("the camera is asleep");

    m_manager.StartAll();
    m_manager.StopAll();

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("the camera is asleep")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[error] [GigEManager] "), HasSubstr(m_known.sSerialNumber))).Times(1));
    EXPECT_THAT(m_log.GetLines(), Not(Contains(HasSubstr("All cameras started"))));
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

    m_manager.StartAll();
    m_manager.StopAll();

    EXPECT_THAT(m_log.GetLines(), Contains("[info] [GigEManager] All cameras started successfully.").Times(2));
}

TEST_F(CGigEManagerTest, shouldStopEachCameraOnlyOnce)
{
    {
        CGigEManager manager{m_folder.GetPath().string(), m_log.GetLogger()};
        ASSERT_TRUE(manager.Initialize());
        manager.StartAll();
        manager.StopAll();
    }

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Acquisition stopped")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Each(StartsWith("[info] ")));
}

TEST_F(CGigEManagerTest, shouldNotReportSuccessWhenCameraCannotStop)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_camera.RefuseToStop("the camera is asleep");

    m_manager.StopAll();

    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("the camera is asleep")).Times(1));
    EXPECT_THAT(m_log.GetLines(), Not(Contains(HasSubstr("stopped successfully"))));
    EXPECT_EQ(m_log.GetLines().back(), "[info] [GigEManager] Capture ended.");
}

TEST_F(CGigEManagerTest, shouldLogAfterStop)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_manager.StopAll();

    m_manager.TriggerSingle("unknown");

    EXPECT_THAT(m_log.GetLines().back(), HasSubstr("Camera not found: unknown"));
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
