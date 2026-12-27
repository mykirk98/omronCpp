#include "GigEManager.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <StApi_TL.h>
#include <arpa/inet.h>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CapturedLog.h"
#include "FakeCamera.h"
#include "FakeSystem.h"
#include "GigECamera.h"
#include "ImageFolder.h"
#include "config.h"

using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::EndsWith;
using testing::Ge;
using testing::HasSubstr;
using testing::Le;
using testing::MatchesRegex;
using testing::Not;
using testing::SizeIs;
using testing::StartsWith;

/**
 * @brief Get another camera that `CAMERA_MAP` lists.
 * @return The second camera of the table
 */
static KnownCamera GetOtherKnownCamera()
{
    const auto& [sSerialNumber, assigned] = *std::next(CAMERA_MAP.begin());
    const in_addr hostAddress{.s_addr = inet_addr(assigned.first.c_str()) ^ htonl(1)};
    return {sSerialNumber, assigned.first, assigned.second, inet_ntoa(hostAddress)};
}

/**
 * @brief Get the name that a capture folder has when the capture starts now.
 * @return Local time without a number behind it
 */
static std::string GetNameForNow()
{
    const std::time_t now = std::time(nullptr);
    std::ostringstream name;
    name << std::put_time(std::localtime(&now), "%Y-%m-%d_%H-%M-%S");
    return name.str();
}

/**
 * @brief Wait until a second has just begun.
 * @return Name that a capture folder has when the capture starts in this second
 */
static std::string WaitForNextSecond()
{
    const std::string sCurrent = GetNameForNow();
    std::string sNext = sCurrent;
    while (sNext == sCurrent)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        sNext = GetNameForNow();
    }
    return sNext;
}

/**
 * @brief Fixture with a manager that finds one simulated camera.
 */
class CGigEManagerTest : public testing::Test
{
protected:
    /**
     * @brief Get the file of a frame in the capture that was started last.
     * @param frameID Number of the frame
     * @return Path of the file, which exists once the frame is saved
     */
    std::filesystem::path GetFile(uint64_t frameID) const
    {
        return GetImageFile(m_folder.GetCaptures().back(), m_known, frameID);
    }

    const CCapturedLog m_log;
    const KnownCamera m_known{GetKnownCamera()};
    CFakeCamera m_camera{m_known.sSerialNumber, m_known.sHostAddress};
    CFakeSystem m_system{m_camera};
    const CImageFolder m_folder;
    CGigEManager m_manager{m_folder.GetPath().string(), m_log.GetLogger()};
};

TEST_F(CGigEManagerTest, shouldSaveCapturedImage)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_manager.StopAll();

    EXPECT_THAT(LoadPixels(GetFile(1)), Each(1));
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
        EXPECT_TRUE(std::filesystem::exists(GetFile(frameID))) << "frame " << frameID;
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

TEST_F(CGigEManagerTest, shouldKeepImagesOfEarlierCapture)
{
    ASSERT_TRUE(m_manager.Initialize());
    for (int iCapture = 0; iCapture < 2; ++iCapture)
    {
        m_manager.StartAll();
        m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
        m_manager.StopAll();
    }

    const std::vector<std::filesystem::path> captures = m_folder.GetCaptures();
    ASSERT_THAT(captures, SizeIs(2));
    EXPECT_THAT(LoadPixels(GetImageFile(captures[0], m_known, 1)), Each(1));
    EXPECT_THAT(LoadPixels(GetImageFile(captures[1], m_known, 1)), Each(1));
}

TEST_F(CGigEManagerTest, shouldSaveLateImageWithItsOwnCapture)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_camera.FailToStopReceivingOnce("the stream is busy");
    m_manager.StopAll();
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);

    m_manager.StartAll();
    m_manager.StopAll();

    const std::vector<std::filesystem::path> captures = m_folder.GetCaptures();
    ASSERT_THAT(captures, SizeIs(2));
    EXPECT_TRUE(std::filesystem::exists(GetImageFile(captures[0], m_known, 1)));
    EXPECT_FALSE(std::filesystem::exists(GetImageFile(captures[1], m_known, 1)));
}

TEST_F(CGigEManagerTest, shouldNameCaptureFolderAfterLocalStartTime)
{
    const std::string sEarliest = GetNameForNow();
    m_manager.StartAll();
    const std::string sLatest = GetNameForNow();

    const std::vector<std::filesystem::path> captures = m_folder.GetCaptures();
    ASSERT_THAT(captures, SizeIs(1));
    const std::string sName = captures[0].filename().string();
    EXPECT_THAT(sName, MatchesRegex("[0-9]{4}-[0-9]{2}-[0-9]{2}_[0-9]{2}-[0-9]{2}-[0-9]{2}"));
    EXPECT_THAT(sName, AllOf(Ge(sEarliest), Le(sLatest)));
}

TEST_F(CGigEManagerTest, shouldNumberCaptureFoldersOfSameSecond)
{
    constexpr int MAX_TRIES = 5;
    std::string sSecond;
    bool bSameSecond = false;
    for (int iTry = 0; iTry < MAX_TRIES && !bSameSecond; ++iTry)
    {
        std::filesystem::remove_all(m_folder.GetPath());
        sSecond = WaitForNextSecond();
        for (int iCapture = 0; iCapture < 3; ++iCapture)
        {
            m_manager.StopAll();
            m_manager.StartAll();
        }
        bSameSecond = GetNameForNow() == sSecond;
        m_manager.StopAll();
    }
    ASSERT_TRUE(bSameSecond) << "This computer was too slow to start three captures in one second, in each of " << MAX_TRIES << " tries.";

    const std::filesystem::path first = m_folder.GetPath() / sSecond;
    EXPECT_THAT(m_folder.GetCaptures(), ElementsAre(first, first.string() + "-2", first.string() + "-3"));
}

TEST_F(CGigEManagerTest, shouldLogCauseAndEachImageWhenBaseFolderCannotBeCreated)
{
    std::ofstream{m_folder.GetPath()}; // a file is in the way of the folder
    const std::string sBaseFolder = (m_folder.GetPath() / "images").string();
    CGigEManager manager{sBaseFolder, m_log.GetLogger()};
    ASSERT_TRUE(manager.Initialize());

    EXPECT_NO_THROW(manager.StartAll());
    m_camera.DeliverImage(1, StApi::StPFNC_Mono8);
    m_camera.DeliverImage(2, StApi::StPFNC_Mono8);
    manager.StopAll();

    EXPECT_THAT(m_log.GetLines(), Contains("[error] [GigEManager] Failed to create folder " + sBaseFolder + ": Not a directory").Times(1));
    EXPECT_THAT(m_log.GetLines(), Contains(HasSubstr("Failed to create folder")).Times(1));
    for (const std::string sFile : {"-1.bmp", "-2.bmp"})
    {
        EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[error] [ThreadPool] Failed to save "), HasSubstr(m_known.sSerialNumber + sFile))).Times(1));
    }
}

TEST_F(CGigEManagerTest, shouldLogCauseWhenCaptureFolderCannotBeCreated)
{
    std::filesystem::create_directory(m_folder.GetPath());
    std::filesystem::permissions(m_folder.GetPath(), std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);

    EXPECT_NO_THROW(m_manager.StartAll());
    m_manager.StopAll();

    EXPECT_THAT(m_log.GetLines(), Contains(AllOf(StartsWith("[error] [GigEManager] Failed to create folder " + (m_folder.GetPath() / "").string()), EndsWith(": Permission denied"))).Times(1));
}

TEST(CGigEManagerWithTwoCamerasTest, shouldSaveImagesOfBothCamerasInSameCaptureFolder)
{
    const CCapturedLog log;
    const KnownCamera known = GetKnownCamera();
    const KnownCamera otherKnown = GetOtherKnownCamera();
    CFakeCamera camera{known.sSerialNumber, known.sHostAddress};
    CFakeCamera otherCamera{otherKnown.sSerialNumber, otherKnown.sHostAddress};
    CFakeSystem system{camera, otherCamera};
    const CImageFolder folder;
    CGigEManager manager{folder.GetPath().string(), log.GetLogger()};
    ASSERT_TRUE(manager.Initialize());

    manager.StartAll();
    camera.DeliverImage(1, StApi::StPFNC_Mono8);
    otherCamera.DeliverImage(2, StApi::StPFNC_Mono8);
    manager.StopAll();

    const std::vector<std::filesystem::path> captures = folder.GetCaptures();
    ASSERT_THAT(captures, SizeIs(1));
    EXPECT_THAT(LoadPixels(GetImageFile(captures[0], known, 1)), Each(1));
    EXPECT_THAT(LoadPixels(GetImageFile(captures[0], otherKnown, 2)), Each(2));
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

    EXPECT_THAT(LoadPixels(GetFile(1)), Each(1));
}

TEST_F(CGigEManagerTest, shouldIgnoreSecondStart)
{
    ASSERT_TRUE(m_manager.Initialize());
    m_manager.StartAll();
    m_manager.StartAll();

    EXPECT_EQ(m_camera.GetStartCount(), 1);
    EXPECT_THAT(m_folder.GetCaptures(), SizeIs(1));
}
