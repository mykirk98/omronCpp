#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraFrame.h"
#include "CameraLink.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraPreset.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSearch.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CameraTuning.h"
#include "CameraWatch.h"
#include "CheckedCamera.h"
#include "CurrentBasis.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeCameraWatchObserver.h"
#include "FakeCaptureObserver.h"
#include "FakeClock.h"
#include "FakeFrameObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakeRosterObserver.h"
#include "FakeSessionObserver.h"
#include "InspectionSession.h"
#include "LiveCapture.h"
#include "LocalTime.h"
#include "Mode.h"
#include "NetworkSurvey.h"
#include "PresetFile.h"
#include "PresetShelf.h"
#include "ReferenceFiles.h"
#include "ReferenceShelf.h"
#include "RoomyCaptureStore.h"
#include "SettingsFile.h"
#include "SettingsKeeper.h"
#include "SharedCameraGateway.h"
#include "TempFolder.h"
#include "UsedMemory.h"
#include "VirtualLight.h"
#include "WaitUntil.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::_;
using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::Field;
using testing::IsEmpty;
using testing::Key;
using testing::Not;
using testing::Optional;
using testing::Pair;
using testing::SizeIs;
using testing::UnorderedElementsAreArray;
using testing::VariantWith;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 30, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};
static constexpr milliseconds STEP{250};         // The program looks after the cameras this often, and here each of them sends one image meanwhile.
static constexpr double IMAGES_PER_SECOND = 4.0; // What comes of that.
static constexpr int IMAGE_SIDE = 200;           // In pixels of 1 byte, so many that images which pile up show in the memory.
static constexpr seconds A_WHILE{60};            // Longer than the computer can need to connect, however busy it is, because that counts as time too.

// In the order in which they are checked, which is neither that of the names nor that of the search. SERIAL5, SERIAL8 and SERIAL9 are left out.
static const std::vector<std::string> CHECKED{"SERIAL6", "SERIAL2", "SERIAL7", "SERIAL4", "SERIAL1", "SERIAL3"};

namespace
{
/**
 * @brief The camera workspace and the capture of the inspection workspace, put together as in the program but without the screen and its threads. The time goes on only when a test says so.
 */
class CCameraProgram final
{
public:
    /**
     * @param network Cameras, which must outlive this object.
     * @param programFolder Full path of the folder that the program keeps its files in.
     * @param capturesFolder Full path of the folder that the images of the inspection go to.
     */
    CCameraProgram(CFakeCameraNetwork& network, const std::filesystem::path& programFolder, const std::filesystem::path& capturesFolder)
        : m_network{network},
          m_presetFile{programFolder},
          m_referenceFiles{programFolder},
          m_settingsFile{programFolder},
          m_captureStore{capturesFolder}
    {
    }

    /** @brief Search for cameras. */
    void Find()
    {
        static_cast<void>(m_search.Run(std::nullopt, {}));
    }

    /**
     * @brief Check cameras one right after the other, then let the program connect to all of them.
     * @param serialNumbers Serial numbers of the cameras in the order of the checks.
     */
    void Connect(const std::vector<std::string>& serialNumbers)
    {
        for (const std::string& sSerialNumber : serialNumbers)
        {
            m_link.Check(sSerialNumber);
        }
        Settle();
    }

    /**
     * @brief Remove the checks of cameras one right after the other, then let the program disconnect all of them.
     * @param serialNumbers Serial numbers of the cameras.
     */
    void Disconnect(const std::vector<std::string>& serialNumbers)
    {
        for (const std::string& sSerialNumber : serialNumbers)
        {
            m_link.Uncheck(sSerialNumber);
        }
        Settle();
    }

    /**
     * @brief Let time go by, in which the program looks after the cameras as it always does.
     * @param duration Multiple of `STEP`.
     * @param sending Serial numbers of the cameras that send an image in every step.
     */
    void PassTime(milliseconds duration, const std::vector<std::string>& sending)
    {
        for (milliseconds passed{0}; passed < duration; passed += STEP)
        {
            m_now += STEP;
            for (const std::string& sSerialNumber : sending)
            {
                m_network.GetCamera(sSerialNumber).SendFrame({.image = cv::Mat(IMAGE_SIDE, IMAGE_SIDE, CV_8UC1, cv::Scalar{128.0}), .receivedAt = m_now});
            }
            m_watch.Tick(m_now);
            Settle();
        }
    }

    /**
     * @brief Read the time that the test has let go by.
     * @return Time of the program.
     */
    [[nodiscard]] steady_clock::time_point GetNow() const noexcept
    {
        return m_now;
    }

    /** @brief Go to the time that the clock of the computer shows, which is always later. */
    void SkipToThePresent()
    {
        m_now = steady_clock::now();
    }

    /**
     * @brief Capture images as the start button of the inspection workspace does, which other threads may call beside the rest.
     * @param sSerialNumber Serial number of the camera.
     * @param stopToken A stop ends the capture.
     * @return How many images were captured, and the problem if one ended the capture.
     */
    [[nodiscard]] CaptureOutcome Capture(const std::string& sSerialNumber, std::stop_token stopToken)
    {
        return m_liveCapture.Run(m_network.GetCamera(sSerialNumber).GetCamera(), m_captureObserver, std::move(stopToken));
    }

    /**
     * @brief Get what connects to the cameras.
     * @return The one of this program.
     */
    [[nodiscard]] CCameraLink& GetLink() noexcept
    {
        return m_link;
    }

    /**
     * @brief Get what changes the settings of the cameras.
     * @return The one of this program.
     */
    [[nodiscard]] CCameraTuning& GetTuning() noexcept
    {
        return m_tuning;
    }

    /**
     * @brief Pick the cameras of the list with a status.
     * @param status Status to look for.
     * @return Serial numbers of the cameras in the order of the list.
     */
    [[nodiscard]] std::vector<std::string> ListCameras(CameraStatus status) const
    {
        std::vector<std::string> serialNumbers;
        for (const CameraRow& row : m_rosterObserver.GetCalls().back().rows)
        {
            if (row.status == status)
            {
                serialNumbers.push_back(row.camera.sSerialNumber);
            }
        }

        return serialNumbers;
    }

    /**
     * @brief Read how fast the images arrive that a person sees.
     * @return Images per second of each connected camera, by its serial number.
     */
    [[nodiscard]] std::map<std::string, double> GetRates() const
    {
        std::map<std::string, double> rates;
        for (const CameraStats& camera : m_watchObserver.GetStatsCalls().back().cameras)
        {
            rates[camera.sSerialNumber] = camera.receivedPerSecond;
        }

        return rates;
    }

    /**
     * @brief Count the images that the window got.
     * @param sSerialNumber Serial number of the camera that sent them.
     * @return Number of images so far.
     */
    [[nodiscard]] size_t CountImages(const std::string& sSerialNumber) const
    {
        return m_frameObserver.GetCount(sSerialNumber);
    }

    /**
     * @brief Read the notice of the camera workspace.
     * @return Notice that a person sees, or nothing.
     */
    [[nodiscard]] std::optional<CameraNotice> GetNotice() const
    {
        return m_noticeObserver.GetVisible();
    }

    /**
     * @brief Read the log.
     * @return Every line in its order.
     */
    [[nodiscard]] std::vector<std::string> GetLogLines() const
    {
        return m_logger.GetLines();
    }

private:
    /** @brief Do every task that is due. */
    void Settle()
    {
        while (m_link.SettleNext(m_now, {}))
        {
        }
    }

    CFakeCameraNetwork& m_network;
    // Long before the real time, so that a test can go through minutes and still skip to the present after that.
    steady_clock::time_point m_now = steady_clock::now() - std::chrono::hours{1};

    // Each member uses only those above it, which therefore live longer.
    CFakeLogger m_logger;
    const CFakeClock m_clock{NOW};
    CFakeRosterObserver m_rosterObserver;
    CFakeCameraSettingsObserver m_settingsObserver;
    CFakeFrameObserver m_frameObserver;
    CFakeCameraNoticeObserver m_noticeObserver;
    CFakeCameraWatchObserver m_watchObserver;
    CPresetFile m_presetFile;
    CReferenceFiles m_referenceFiles;
    CSettingsFile m_settingsFile;
    CRoomyCaptureStore m_captureStore;

    CCameraNoticeBoard m_notices{m_noticeObserver, m_logger};
    CPresetShelf m_presets{m_presetFile};
    CCameraRoster m_roster{m_rosterObserver};
    CCameraLink m_link{m_roster, m_notices, m_network, {.settings = m_settingsObserver, .frames = m_frameObserver}, m_logger};
    CCameraTuning m_tuning{m_roster, m_presets, m_notices, m_clock, m_logger};
    CCameraWatch m_watch{m_roster, m_notices, m_watchObserver};
    CSharedCameraGateway m_gateway{m_network, m_roster, m_notices, m_logger};
    CCameraSearch m_search{m_gateway, m_logger};

    std::vector<std::string> m_captureCalls; ///< What the fake below writes down, which these tests do not need
    CFakeCaptureObserver m_captureObserver{m_captureCalls};
    CVirtualLight m_light;
    CFakeSessionObserver m_screenList;
    CSettingsKeeper m_settings{m_settingsFile, m_logger};
    CReferenceShelf m_references{m_referenceFiles, m_logger};
    CInspectionSession m_liveSession{m_screenList};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};
    CLiveCapture m_liveCapture{m_liveSession, m_liveBasis, {.camera = m_gateway, .light = m_light, .store = m_captureStore, .clock = m_clock, .logger = m_logger}};
};
} // namespace

/** @brief List the checked cameras without one of them. */
static std::vector<std::string> ListOthers(const std::string& sSerialNumber)
{
    std::vector<std::string> others = CHECKED;
    std::erase(others, sSerialNumber);
    return others;
}

/** @brief Nine cameras, whose values stay when the program ends, and the program, which was just started and has found them. */
class CCameraWorkspaceTest : public testing::Test
{
protected:
    void SetUp() override
    {
        m_program->Find();
    }

    /** @brief End the program and start it again, with nothing left but the cameras and its files. */
    void Restart()
    {
        m_program->GetLink().CloseAll();
        m_program.reset();
        m_program.emplace(m_network, m_programFolder, m_capturesFolder);
        m_program->Find();
    }

    /** @brief Turn a camera off and on, after which it has the values that it had when the test began. */
    void TurnOffAndOn(const std::string& sSerialNumber)
    {
        CFakeCameraNetwork untouched;
        CFakeLiveCamera& camera = m_network.GetCamera(sSerialNumber);
        camera.SetShooting(untouched.GetCamera(sSerialNumber).GetShooting());
        camera.SetClockSync(untouched.GetCamera(sSerialNumber).IsClockSyncOn());
        for (const CameraSetting setting : {CameraSetting::Exposure, CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue})
        {
            camera.SetValue(setting, untouched.GetCamera(sSerialNumber).GetValue(setting));
        }
    }

    /** @brief Pull the cable of a camera while the others go on, and plug it in again before the program tries to connect. */
    void LoseForAMoment(const std::string& sSerialNumber, const std::vector<std::string>& others)
    {
        m_network.GetCamera(sSerialNumber).SetResponding(false);
        m_program->PassTime(CCameraWatch::LOST_AFTER, others);
        EXPECT_THAT(m_program->ListCameras(CameraStatus::Lost), ElementsAre(sSerialNumber));

        m_network.GetCamera(sSerialNumber).SetResponding(true);
        m_program->PassTime(CCameraRoster::RETRY_INTERVAL, others);
        EXPECT_THAT(m_program->ListCameras(CameraStatus::Lost), IsEmpty());
    }

    /** @brief Write down when a camera captures, whether it matches its clock and what its values are. */
    [[nodiscard]] std::string Describe(const std::string& sSerialNumber)
    {
        const CFakeLiveCamera& camera = m_network.GetCamera(sSerialNumber);
        const auto getValue = [&camera](CameraSetting setting) { return camera.GetValue(setting).value; };
        return std::format("{} {}, clock sync {}, {} ms, {} dB, {} per second, red {}, blue {}", camera.GetShooting().sMode, camera.GetShooting().sSignalSource, camera.IsClockSyncOn() ? "on" : "off",
                           getValue(CameraSetting::Exposure), getValue(CameraSetting::Gain), getValue(CameraSetting::FrameRate), getValue(CameraSetting::BalanceRed), getValue(CameraSetting::BalanceBlue));
    }

    /** @brief Write that down for each of the nine cameras, by its serial number. */
    [[nodiscard]] std::map<std::string, std::string> DescribeAll()
    {
        std::map<std::string, std::string> descriptions;
        for (const FoundCamera& found : CFakeCameraNetwork::GetSurvey().cameras)
        {
            descriptions[found.camera.sSerialNumber] = Describe(found.camera.sSerialNumber);
        }

        return descriptions;
    }

    /** @brief List the serial numbers of the cameras in the order in which the program used them, each time that it went on to another one. */
    [[nodiscard]] std::vector<std::string> ListUsedCameras() const
    {
        std::vector<std::string> serialNumbers;
        for (const std::string& sCall : m_network.GetCalls())
        {
            if (sCall.starts_with("SERIAL"))
            {
                serialNumbers.push_back(sCall.substr(0, sCall.find(' ')));
            }
        }

        const auto repeated = std::ranges::unique(serialNumbers);
        serialNumbers.erase(repeated.begin(), repeated.end());
        return serialNumbers;
    }

    const CTempFolder m_folder;
    const std::filesystem::path m_programFolder = m_folder.GetPath() / "VisionInspector";
    const std::filesystem::path m_capturesFolder = m_folder.GetPath() / "captures";
    CFakeCameraNetwork m_network;
    std::optional<CCameraProgram> m_program{std::in_place, m_network, m_programFolder, m_capturesFolder};
};

TEST_F(CCameraWorkspaceTest, shouldConnectToOneCheckedCameraAfterTheOther)
{
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Found), SizeIs(9));
    EXPECT_THAT(m_network.GetCalls(), ElementsAre("Find 30000ms"));

    m_program->Connect(CHECKED);

    // The program was done with each camera before it began with the next one.
    EXPECT_EQ(ListUsedCameras(), CHECKED);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Connected), UnorderedElementsAreArray(CHECKED));
    m_program->PassTime(A_WHILE, CHECKED);
    EXPECT_THAT(m_program->GetRates(), AllOf(SizeIs(CHECKED.size()), Each(Pair(_, IMAGES_PER_SECOND))));
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);
}

TEST_F(CCameraWorkspaceTest, shouldGoOnWithALostCameraAsBeforeTheLoss)
{
    const std::vector<std::string> others = ListOthers("SERIAL3");
    m_program->Connect(CHECKED);
    m_program->PassTime(A_WHILE, CHECKED);
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Exposure, 12.5, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Gain, 6.0, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::BalanceRed, 40.0, m_program->GetNow());
    const std::string sBefore = Describe("SERIAL3");

    m_network.GetCamera("SERIAL3").SetResponding(false);
    m_program->PassTime(CCameraWatch::LOST_AFTER - STEP, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Connected), UnorderedElementsAreArray(CHECKED));
    m_program->PassTime(STEP, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Lost), ElementsAre("SERIAL3"));
    EXPECT_THAT(m_program->GetNotice(), Optional(VariantWith<CameraLost>(Field(&CameraLost::camera, m_network.GetCamera("SERIAL3").GetCamera()))));
    EXPECT_THAT(m_program->GetRates(), AllOf(SizeIs(others.size()), Each(Pair(_, IMAGES_PER_SECOND))));

    TurnOffAndOn("SERIAL3");
    m_network.GetCamera("SERIAL3").SetResponding(true);
    EXPECT_NE(Describe("SERIAL3"), sBefore);
    m_program->PassTime(CCameraRoster::RETRY_INTERVAL - STEP, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Lost), ElementsAre("SERIAL3"));
    m_program->PassTime(STEP, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Connected), UnorderedElementsAreArray(CHECKED));
    EXPECT_THAT(m_network.GetCamera("SERIAL3").GetCalls(), Contains("Open 5000ms").Times(1));
    EXPECT_EQ(Describe("SERIAL3"), sBefore);
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);

    m_program->PassTime(A_WHILE, CHECKED);
    EXPECT_THAT(m_program->GetRates(), AllOf(SizeIs(CHECKED.size()), Each(Pair(_, IMAGES_PER_SECOND))));
}

TEST_F(CCameraWorkspaceTest, shouldLeaveTheCamerasAsTheyWereExceptForWhatAPersonChanged)
{
    m_network.GetCamera("SERIAL6").SetShooting({.sMode = "Off", .sSignalSource = "Line1"});
    m_network.GetCamera("SERIAL7").SetClockSync(true);
    std::map<std::string, std::string> expected = DescribeAll();
    m_program->Connect(CHECKED);
    m_program->PassTime(A_WHILE, CHECKED);
    for (const std::string& sSerialNumber : CHECKED)
    {
        EXPECT_NE(Describe(sSerialNumber), expected.at(sSerialNumber));
    }

    m_program->GetTuning().Set("SERIAL1", CameraSetting::Gain, 6.0, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Exposure, 12.5, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::FrameRate, 5.0, m_program->GetNow());
    m_program->Disconnect(CHECKED);

    expected["SERIAL1"] = "On Line0, clock sync off, 10 ms, 6 dB, 70.78 per second, red 24, blue 94";
    expected["SERIAL3"] = "On Line0, clock sync off, 12.5 ms, 0 dB, 5 per second, red 24, blue 94";
    EXPECT_EQ(DescribeAll(), expected);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Found), SizeIs(9));
    for (const std::string sSerialNumber : {"SERIAL5", "SERIAL8", "SERIAL9"})
    {
        EXPECT_THAT(m_network.GetCamera(sSerialNumber).GetCalls(), IsEmpty());
    }
}

TEST_F(CCameraWorkspaceTest, shouldLoadAPresetAfterARestart)
{
    // Like a real camera, which uses slightly less than the frame rate that it gets.
    m_network.GetCamera("SERIAL3").SetFollower(CameraSetting::FrameRate, CameraSetting::FrameRate, [](double frameRate) { return SettingValue{.value = frameRate * 0.99998, .minimum = 0.06, .maximum = 21.95}; });
    m_program->Connect({"SERIAL3"});
    // Values with more digits than a person sees.
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Exposure, 100.0 / 3.0, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Gain, 6.04, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::FrameRate, 7.0, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::BalanceRed, 31.7, m_program->GetNow());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::BalanceBlue, 88.8, m_program->GetNow());
    const std::string sWhenSaved = Describe("SERIAL3");
    EXPECT_THAT(m_program->GetTuning().SavePreset("SERIAL3", "금속 부품 · 기본"), Optional(SizeIs(1)));

    Restart();
    TurnOffAndOn("SERIAL3");
    ASSERT_THAT(m_program->GetTuning().StartUp(), SizeIs(1));
    m_program->Connect({"SERIAL3"});
    EXPECT_NE(Describe("SERIAL3"), sWhenSaved);

    m_program->GetTuning().LoadPreset("SERIAL3", "금속 부품 · 기본", m_program->GetNow());
    EXPECT_EQ(Describe("SERIAL3"), sWhenSaved);
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);
}

TEST_F(CCameraWorkspaceTest, shouldShowTheOtherCamerasWhileTheInspectionCapturesWithOne)
{
    const std::vector<std::string> others = ListOthers("SERIAL3");
    const std::string sFirst = Describe("SERIAL3");
    m_program->Connect(CHECKED);
    m_program->PassTime(A_WHILE, CHECKED);

    std::atomic<size_t> imageCount = 0;
    m_network.GetCamera("SERIAL3").SetAnswer([&imageCount](size_t number) {
        // So that the inspection does not fill the folder while this thread is busy.
        std::this_thread::sleep_for(milliseconds{1});
        imageCount = number;
        return CameraFrame{.image = cv::Mat(8, 8, CV_8UC3, cv::Scalar::all(128.0)), .receivedAt = steady_clock::now()};
    });
    CaptureOutcome outcome;
    // It stops with the end of the test, also when the test fails before that.
    std::jthread inspection{[this, &outcome](const std::stop_token& stopToken) { outcome = m_program->Capture("SERIAL3", stopToken); }};
    ASSERT_TRUE(WaitUntil([&imageCount] { return imageCount >= 3; }));

    // Long enough to lose a camera that sends no images.
    m_program->PassTime(2 * CCameraWatch::LOST_AFTER, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Inspecting), ElementsAre("SERIAL3"));
    EXPECT_THAT(m_program->GetRates(), AllOf(SizeIs(others.size()), Each(Pair(_, IMAGES_PER_SECOND)), Not(Contains(Key("SERIAL3")))));

    // The camera comes back at a time of the real clock, from which the program waits for an image.
    m_program->SkipToThePresent();
    inspection.request_stop();
    inspection.join();
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_EQ(outcome.capturedCount, imageCount);
    EXPECT_THAT(ListNames(m_capturesFolder / "2026-12-30_09-30-05" / "5MP_1"), SizeIs(outcome.capturedCount));

    m_program->PassTime(CCameraWatch::LOST_AFTER - STEP, others);
    EXPECT_THAT(m_program->ListCameras(CameraStatus::Connected), UnorderedElementsAreArray(CHECKED));
    m_program->PassTime(CCameraWatch::RATE_WINDOW, CHECKED);
    EXPECT_THAT(m_program->GetRates(), AllOf(SizeIs(CHECKED.size()), Each(Pair(_, IMAGES_PER_SECOND))));

    m_program->Disconnect(CHECKED);
    EXPECT_EQ(Describe("SERIAL3"), sFirst);
}

TEST_F(CCameraWorkspaceTest, shouldNotTellAgainAboutImagesFromBeforeTheFrameRateWasHalved)
{
    const auto isNotReceived = [](uint64_t lostCount) { return Optional(VariantWith<ImagesNotReceived>(Field(&ImagesNotReceived::lostCount, lostCount))); };
    CFakeLiveCamera& camera = m_network.GetCamera("SERIAL6");
    m_program->Connect({"SERIAL6"});
    m_program->GetTuning().Set("SERIAL6", CameraSetting::FrameRate, 8.0, m_program->GetNow());
    camera.SetLostFrameCount(37);
    m_program->PassTime(STEP, {"SERIAL6"});
    ASSERT_THAT(m_program->GetNotice(), isNotReceived(37));

    m_program->GetTuning().HalveFrameRate("SERIAL6", m_program->GetNow());
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);
    // Sent before, but only the next image shows that it is missing.
    camera.SetLostFrameCount(38);
    m_program->PassTime(CCheckedCamera::LATE_LOSS_TIME - STEP, {"SERIAL6"});
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);

    camera.SetLostFrameCount(40);
    m_program->PassTime(STEP, {"SERIAL6"});
    EXPECT_EQ(m_program->GetNotice(), std::nullopt);
    camera.SetLostFrameCount(41);
    m_program->PassTime(STEP, {"SERIAL6"});
    EXPECT_THAT(m_program->GetNotice(), isNotReceived(3));
}

TEST_F(CCameraWorkspaceTest, shouldLogWhatHappensWithACameraInItsOrder)
{
    m_program->Connect({"SERIAL3"});
    m_program->PassTime(A_WHILE, {"SERIAL3"});
    LoseForAMoment("SERIAL3", {});
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Exposure, 12.5, m_program->GetNow());
    ASSERT_TRUE(m_program->GetTuning().SavePreset("SERIAL3", "bright").has_value());
    m_program->GetTuning().Set("SERIAL3", CameraSetting::Exposure, 20.0, m_program->GetNow());
    m_program->GetTuning().LoadPreset("SERIAL3", "bright", m_program->GetNow());
    m_program->Disconnect({"SERIAL3"});

    EXPECT_THAT(m_program->GetLogLines(), ElementsAre("[info] cameras_found count=9",
                                                      "[info] camera_value_changed camera=5MP_1 name=clock_sync from=false to=true by=program",
                                                      "[info] camera_value_changed camera=5MP_1 name=shooting_mode from=\"On Line0\" to=\"Off Line0\" by=program",
                                                      "[info] camera_value_changed camera=5MP_1 name=frames_per_second from=21.95 to=3 by=program",
                                                      "[info] camera_connected camera=5MP_1",
                                                      "[error] camera_lost camera=5MP_1 cause=\"no image for 5s\"",
                                                      "[info] camera_reconnected camera=5MP_1",
                                                      "[info] camera_value_changed camera=5MP_1 name=exposure_ms from=10 to=12.5 by=user",
                                                      "[info] preset_saved preset=bright camera=5MP_1",
                                                      "[info] camera_value_changed camera=5MP_1 name=exposure_ms from=12.5 to=20 by=user",
                                                      "[info] camera_value_changed camera=5MP_1 name=exposure_ms from=20 to=12.5 by=user",
                                                      "[info] preset_loaded preset=bright camera=5MP_1",
                                                      "[info] camera_value_changed camera=5MP_1 name=shooting_mode from=\"Off Line0\" to=\"On Line0\" by=program",
                                                      "[info] camera_value_changed camera=5MP_1 name=clock_sync from=true to=false by=program",
                                                      "[info] camera_disconnected camera=5MP_1"));
}

// The limit of docs/camera/spec.md, section 8.3.
TEST_F(CCameraWorkspaceTest, shouldNotNeedMoreMemoryForMoreImages)
{
    static constexpr size_t FEW = 600;
    static constexpr size_t MANY = 6000;
    static constexpr int64_t LIMIT = 100'000'000;
    m_program->Connect(CHECKED);

    // The pixels that a single camera sends between the two take twice the limit.
    m_program->PassTime(FEW * STEP, CHECKED);
    const int64_t usedMemory = GetUsedMemory();
    m_program->PassTime((MANY - FEW) * STEP, CHECKED);

    EXPECT_LE(GetUsedMemory() - usedMemory, LIMIT);
    for (const std::string& sSerialNumber : CHECKED)
    {
        EXPECT_EQ(m_program->CountImages(sSerialNumber), MANY);
    }
}

TEST_F(CCameraWorkspaceTest, shouldLeaveEveryCameraAsItWasWhenTheProgramEnds)
{
    const std::map<std::string, std::string> first = DescribeAll();
    m_program->Connect(CHECKED);
    m_program->PassTime(A_WHILE, CHECKED);
    LoseForAMoment("SERIAL7", ListOthers("SERIAL7"));
    m_network.GetCamera("SERIAL4").SetBalanceEnds(false);
    m_program->GetTuning().BalanceOnce("SERIAL4", steady_clock::now());
    // The program ends before it gets to these two.
    m_program->GetLink().Uncheck("SERIAL2");
    m_program->GetLink().Check("SERIAL5");

    m_program->GetLink().CloseAll();

    EXPECT_EQ(DescribeAll(), first);
    for (const auto& [sSerialNumber, sDescription] : first)
    {
        EXPECT_FALSE(m_network.GetCamera(sSerialNumber).IsConnected()) << sSerialNumber;
    }
    EXPECT_THAT(m_network.GetCamera("SERIAL4").GetCalls(), Contains("StopWhiteBalance"));
    EXPECT_THAT(m_network.GetCamera("SERIAL5").GetCalls(), IsEmpty());
}
