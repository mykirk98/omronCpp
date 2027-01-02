#include "CameraSettingsViewModel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <QCoreApplication>
#include <QList>
#include <QMetaObject>
#include <QMetaProperty>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraEvents.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraPreset.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CameraTuning.h"
#include "CheckedCamera.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeClock.h"
#include "FakeFrameObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakePresetRepository.h"
#include "ILiveCamera.h"
#include "JobThread.h"
#include "LocalTime.h"
#include "LostImages.h"
#include "NetworkSurvey.h"
#include "Notice.h"
#include "PresetShelf.h"
#include "ScreenTestTools.h"
#include "WaitUntil.h"

using std::chrono::steady_clock;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Not;
using testing::Optional;
using testing::SizeIs;
using testing::StartsWith;
using testing::VariantWith;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};
static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 30, .iHour = 9, .iMinute = 5, .iSecond = 0, .iUtcOffsetMinutes = 540};
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused"};
static const std::string LOG_FILE = "/logs/2026-12-30-01.log";

static const std::string COLOR = "SERIAL3";      // 5MP_1, a MODEL-5C
static const std::string SAME_MODEL = "SERIAL4"; // 5MP_2, a MODEL-5C too
static const std::string GREY = "SERIAL1";       // 1MP_1, a MODEL-1M
static const std::string UNCHECKED = "SERIAL2";  // 1MP_2, which no test connects

/** @brief An exposure time and where its slider is for the range of `COLOR` on the screen, 0.01 to 1000 ms, which is five times a factor of ten. */
struct ExposureStop
{
    double position = 0.0; ///< Position of the slider
    double value = 0.0;    ///< Exposure time in ms
};
static constexpr std::array<ExposureStop, 4> EXPOSURE_STOPS{{{.position = 0.0, .value = 0.01}, {.position = 0.2, .value = 0.1}, {.position = 0.6, .value = 10.0}, {.position = 1.0, .value = 1000.0}}};

static const std::string CONNECT_HINT = "카메라를 연결하고 고르면 설정이 여기에 나옵니다.";
static const std::string INSPECTING_HINT = "검사가 쓰는 동안에는 바꿀 수 없습니다.";
static const std::string NOT_SAVED = "설정을 저장하지 못했습니다. 디스크의 남은 공간을 확인해 주세요.";

/** @brief Make a preset whose values every camera of the network takes. */
static CCameraPreset MakePreset(const std::string& sModel, const std::string& sName)
{
    return CCameraPreset::Create({.sModel = sModel, .sName = sName, .exposureMs = 9.5, .gainDb = 6.0, .iFramesPerSecond = 3, .balance = std::nullopt, .savedAt = NOW}).value();
}

/** @brief The program with nine cameras on the network, none of which is connected or selected. */
class CCameraSettingsViewModelTest : public testing::Test
{
protected:
    CCameraSettingsViewModelTest()
    {
        m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
        QCoreApplication::processEvents();
    }

    void TearDown() override
    {
        // The jobs use the other members, so they end first, as in the program.
        ReleaseJobs();
        ReleaseWrite();
        m_cameraThread.Shutdown();
    }

    /** @brief Connect to a camera as the program does, in which it tells its settings before the list calls it connected. */
    void Connect(const std::string& sSerialNumber)
    {
        ASSERT_TRUE(m_roster.Check(sSerialNumber));
        const std::optional<LinkTask> task = m_roster.TakeLinkTask(START);
        ASSERT_TRUE(task && std::holds_alternative<ConnectTask>(*task));

        const CameraDescriptor& camera = std::get<ConnectTask>(*task).camera;
        std::unique_ptr<ILiveCamera> pConnection = m_network.Open(camera, std::chrono::seconds{30}, {}).value();
        std::unique_ptr<CCheckedCamera> pCamera = CCheckedCamera::Create(camera, std::move(pConnection), {.settings = m_events, .frames = m_frameObserver}, m_logger).value();
        ASSERT_TRUE(pCamera->Shoot(ShootingMode::Continuous));
        ASSERT_EQ(m_roster.Admit(std::move(pCamera), START), nullptr);
        QCoreApplication::processEvents();
    }

    /** @brief Connect to a camera and select it. */
    void ConnectAndSelect(const std::string& sSerialNumber)
    {
        Connect(sSerialNumber);
        m_viewModel.SetSelected(sSerialNumber);
    }

    /** @brief Let a connected camera be lost. */
    void Lose(const std::string& sSerialNumber)
    {
        m_roster.Use(sSerialNumber, [&](CCheckedCamera&) { m_roster.MarkLost(sSerialNumber, START); });
        QCoreApplication::processEvents();
    }

    /** @brief Give a connected camera to the inspection. */
    void Lend(const std::string& sSerialNumber)
    {
        ASSERT_TRUE(m_roster.Lend(sSerialNumber, START, {}));
        QCoreApplication::processEvents();
    }

    [[nodiscard]] CFakeLiveCamera& GetCamera(const std::string& sSerialNumber)
    {
        return m_network.GetCamera(sSerialNumber);
    }

    /** @brief Let the camera thread request a set after the jobs posted so far, as the program does, so that no camera takes a value any more until `EndSet`. */
    void RequestSet()
    {
        const CJobThread::Job request = [this](const std::stop_token&) {
            EXPECT_TRUE(m_roster.BeginSet());
            m_events.OnCaptureChanged(1);
        };
        m_cameraThread.Post(request, [] {});
    }

    /** @brief Let the set end, after which its cameras take values again. */
    void EndSet()
    {
        m_roster.EndSet(START);
        m_events.OnCaptureChanged(std::nullopt);
        QCoreApplication::processEvents();
    }

    /** @brief Keep the camera thread busy until `ReleaseJobs` is called, so that no job posted after this begins. */
    void HoldJobs()
    {
        m_bHeld = true;
        m_cameraThread.Post([this](std::stop_token) { m_bHeld.wait(true); }, [] {});
    }

    void ReleaseJobs()
    {
        m_bHeld = false;
        m_bHeld.notify_all();
    }

    /** @brief Keep a camera from answering when it is sent this value, until `ReleaseWrite` is called. */
    void HoldWrite(const std::string& sSerialNumber, double heldValue)
    {
        m_bWriteHeld = true;
        GetCamera(sSerialNumber).SetOnWrite([this, heldValue](CameraSetting, double value) {
            if (value == heldValue)
            {
                m_bWriteHeld.wait(true);
            }
        });
    }

    void ReleaseWrite()
    {
        m_bWriteHeld = false;
        m_bWriteHeld.notify_all();
    }

    /** @brief Wait until the jobs posted so far have ended and the screen shows what they told. */
    void FinishJobs()
    {
        ReleaseJobs();
        WaitForJobs(m_cameraThread);
        QCoreApplication::processEvents();
    }

    /** @brief Let the program go on for longer than `CCameraSettingsViewModel::SEND_INTERVAL`. */
    static void PassTheInterval()
    {
        const steady_clock::time_point end = steady_clock::now() + CCameraSettingsViewModel::SEND_INTERVAL * 3 / 2;
        static_cast<void>(WaitUntil([end] {
            QCoreApplication::processEvents();
            return steady_clock::now() > end;
        }));
    }

    /** @brief Get the values that a camera was sent, in their order. */
    [[nodiscard]] std::vector<std::string> GetWrites(const std::string& sSerialNumber)
    {
        std::vector<std::string> writes;
        std::ranges::copy_if(GetCamera(sSerialNumber).GetCalls(), std::back_inserter(writes), [](const std::string& sCall) { return sCall.starts_with("Write "); });
        return writes;
    }

    /** @brief Let the program go on until a camera was sent a number of values and the screen shows the last answer. */
    void WaitForWrites(const std::string& sSerialNumber, size_t count)
    {
        EXPECT_TRUE(WaitUntil([&] {
            QCoreApplication::processEvents();
            return GetWrites(sSerialNumber).size() >= count;
        }));
        FinishJobs();
    }

    /** @brief Let `COLOR` tell another exposure time. */
    void TellExposure(const SettingValue& exposure)
    {
        const CFakeLiveCamera& camera = GetCamera(COLOR);
        m_events.OnSettingsChanged(COLOR, {.exposure = exposure, .gain = camera.GetValue(CameraSetting::Gain), .frameRate = camera.GetValue(CameraSetting::FrameRate), .balance = std::nullopt}, false);
        QCoreApplication::processEvents();
    }

    /** @brief Load presets as the start of the program does. */
    void StartUpWith(std::vector<CCameraPreset> presets)
    {
        m_repository.SetLoadResult(std::move(presets));
        m_viewModel.StartUp();
        FinishJobs();
    }

    [[nodiscard]] std::string GetPresetNames() const
    {
        return m_viewModel.GetPresetNames().join(", ").toStdString();
    }

    /** @brief Write the texts of all values in one line. */
    [[nodiscard]] std::string GetTexts() const
    {
        return QStringList{m_viewModel.GetExposureText(), m_viewModel.GetGainText(), m_viewModel.GetFrameRateText(), m_viewModel.GetBalanceText()}.join(" | ").toStdString();
    }

    /** @brief Write what a person sees and can press for the state of the selected camera. */
    [[nodiscard]] std::string GetState() const
    {
        return std::format("{}{}{}: {}", m_viewModel.GetKind().toStdString(), m_viewModel.CanChange() ? " canChange" : "", m_viewModel.CanUsePresets() ? " canUsePresets" : "", m_viewModel.GetHintText().toStdString());
    }

    // Declared in the order of the program. The network and the observers are used until the roster has let go of its cameras.
    CCameraEvents m_events;
    CFakeCameraNetwork m_network;
    CFakeFrameObserver m_frameObserver;
    CFakeLogger m_logger;
    CCameraRoster m_roster{m_events};
    CFakePresetRepository m_repository;
    CPresetShelf m_shelf{m_repository};
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_logger};
    CFakeClock m_clock{NOW};
    CCameraTuning m_tuning{m_roster, m_shelf, m_notices, m_clock, m_logger};
    std::atomic<bool> m_bHeld = false;
    std::atomic<bool> m_bWriteHeld = false;
    CJobThread m_cameraThread{m_logger};
    CCameraSettingsViewModel m_viewModel{m_cameraThread, m_tuning, m_notices, m_events, LOG_FILE};
};

// The values of the selected camera

TEST_F(CCameraSettingsViewModelTest, shouldShowTheValuesOfAColorCameraAndWhatTheyCanBecome)
{
    ConnectAndSelect(COLOR);

    EXPECT_EQ(GetState(), "values canChange canUsePresets: ");
    // The camera uses 21.95 images per second, which is its largest value too.
    EXPECT_EQ(GetTexts(), "10 ms | 0.0 dB | 21장 | 빨강 24 · 파랑 94");
    EXPECT_TRUE(m_viewModel.IsColor());
    EXPECT_FALSE(m_viewModel.IsBalancing());
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 0.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMinimum(), 0.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMaximum(), 20.8);
    EXPECT_EQ(m_viewModel.GetFrameRate(), 21);
    EXPECT_EQ(m_viewModel.GetFrameRateMaximum(), 21);
}

TEST_F(CCameraSettingsViewModelTest, shouldTellThatAGreyCameraHasNoWhiteBalance)
{
    GetCamera(GREY).SetValue(CameraSetting::FrameRate, {.value = 2.99994, .minimum = 0.06, .maximum = 70.78});
    ConnectAndSelect(GREY);

    EXPECT_EQ(GetTexts(), "10 ms | 0.0 dB | 3장 | 흑백 카메라에는 없음");
    EXPECT_FALSE(m_viewModel.IsColor());
    EXPECT_EQ(m_viewModel.GetFrameRate(), 3);
    EXPECT_EQ(m_viewModel.GetFrameRateMaximum(), 70);
}

TEST_F(CCameraSettingsViewModelTest, shouldPutTheExposureTimeOnALogarithmicScale)
{
    ConnectAndSelect(COLOR);

    for (const auto& [position, value] : EXPOSURE_STOPS)
    {
        TellExposure({.value = value, .minimum = 0.01, .maximum = 16'000.0});
        EXPECT_NEAR(m_viewModel.GetExposurePosition(), position, 1e-12) << value;
    }
}

TEST_F(CCameraSettingsViewModelTest, shouldTellAnExposureTimeOfMoreThanASecondWithTheSliderAtItsEnd)
{
    GetCamera(COLOR).SetValue(CameraSetting::Exposure, {.value = 5000.0, .minimum = 0.01, .maximum = 16'000.0});
    GetCamera(COLOR).SetValue(CameraSetting::FrameRate, {.value = 0.2, .minimum = 0.06, .maximum = 0.2});
    ConnectAndSelect(COLOR);

    EXPECT_EQ(GetTexts(), "5000 ms | 0.0 dB | 1장 | 빨강 24 · 파랑 94");
    EXPECT_DOUBLE_EQ(m_viewModel.GetExposurePosition(), 1.0);
    EXPECT_EQ(m_viewModel.GetFrameRate(), 1);
    EXPECT_EQ(m_viewModel.GetFrameRateMaximum(), 1);
}

TEST_F(CCameraSettingsViewModelTest, shouldShowAnotherCameraWithoutWaitingForTheCameraThread)
{
    GetCamera(GREY).SetValue(CameraSetting::Gain, {.value = 6.0, .minimum = 0.0, .maximum = 24.0});
    Connect(GREY);
    ConnectAndSelect(COLOR);
    HoldJobs();

    m_viewModel.SetSelected(GREY);

    EXPECT_EQ(GetTexts(), "10 ms | 6.0 dB | 70장 | 흑백 카메라에는 없음");
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 6.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMaximum(), 24.0);
    EXPECT_EQ(m_viewModel.GetDefaultPresetName().toStdString(), "1MP_1");
}

TEST_F(CCameraSettingsViewModelTest, shouldKeepTheSelectionThatThePersonMadeWhenTheListTellsAnother)
{
    ConnectAndSelect(COLOR);

    // The list selects a camera that was just connected, and only the owner of this object decides what comes of that.
    Connect(GREY);

    EXPECT_EQ(m_viewModel.GetDefaultPresetName().toStdString(), "5MP_1");
}

// A camera that cannot be changed

TEST_F(CCameraSettingsViewModelTest, shouldShowAHintInsteadOfValuesForACameraThatIsNotConnected)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    std::ranges::find(survey.cameras, GREY, [](const FoundCamera& found) { return found.camera.sSerialNumber; })->bInUse = true;
    m_roster.ReplaceFound(survey);
    m_roster.BeginInspection(SAME_MODEL);
    ASSERT_TRUE(m_roster.Check(COLOR));
    QCoreApplication::processEvents();

    EXPECT_EQ(GetState(), "hint: " + CONNECT_HINT);
    m_viewModel.SetSelected(UNCHECKED);
    EXPECT_EQ(GetState(), "hint: " + CONNECT_HINT);
    m_viewModel.SetSelected(COLOR);
    EXPECT_EQ(GetState(), "hint: " + CONNECT_HINT);
    m_viewModel.SetSelected(GREY);
    EXPECT_EQ(GetState(), "hint: 다른 프로그램이 쓰고 있는 카메라입니다.");
    // The inspection connected to it on its own, so nobody has read its values.
    m_viewModel.SetSelected(SAME_MODEL);
    EXPECT_EQ(GetState(), "hint: " + INSPECTING_HINT);

    EXPECT_EQ(GetTexts(), " |  |  | ");
    EXPECT_DOUBLE_EQ(m_viewModel.GetExposurePosition(), 0.0);
    EXPECT_EQ(m_viewModel.GetFrameRateMaximum(), 0);
    EXPECT_FALSE(m_viewModel.IsColor());
}

TEST_F(CCameraSettingsViewModelTest, shouldShowTheLastValuesOfACameraThatIsLostOrLent)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    const std::string sTexts = GetTexts();

    Lose(COLOR);
    EXPECT_EQ(GetState(), "values: 다시 연결되면 이 값을 다시 보냅니다.");
    EXPECT_EQ(GetTexts(), sTexts);

    Lend(GREY);
    m_viewModel.SetSelected(GREY);
    EXPECT_EQ(GetState(), "values: " + INSPECTING_HINT);
    EXPECT_EQ(GetTexts(), "10 ms | 0.0 dB | 70장 | 흑백 카메라에는 없음");
}

TEST_F(CCameraSettingsViewModelTest, shouldForgetTheValuesOfACameraThatLostItsCheck)
{
    ConnectAndSelect(COLOR);

    ASSERT_TRUE(m_roster.Uncheck(COLOR));
    QCoreApplication::processEvents();
    EXPECT_EQ(GetState(), "hint: " + CONNECT_HINT);

    m_roster.BeginInspection(COLOR);
    QCoreApplication::processEvents();
    EXPECT_EQ(GetState(), "hint: " + INSPECTING_HINT);

    // The camera may have got other values since then, which it tells only at the end of the connecting.
    m_roster.EndInspection(COLOR);
    ASSERT_TRUE(m_roster.Check(COLOR));
    QCoreApplication::processEvents();
    EXPECT_EQ(GetState(), "hint: " + CONNECT_HINT);
}

TEST_F(CCameraSettingsViewModelTest, shouldDoNothingToACameraThatCannotBeChanged)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    const auto tryAll = [this] {
        m_viewModel.SetExposurePosition(0.5, true);
        m_viewModel.SetFrameRate(2, true);
        m_viewModel.SetGain(3.0, false);
        m_viewModel.BalanceOnce();
        m_viewModel.StopBalance();
        m_viewModel.LoadPreset(0);
        FinishJobs();
    };

    tryAll();
    ConnectAndSelect(COLOR);
    Lend(COLOR);
    const std::vector<std::string> calls = GetCamera(COLOR).GetCalls();
    tryAll();

    EXPECT_EQ(GetCamera(COLOR).GetCalls(), calls);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 0.0);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

// A person changes a value

TEST_F(CCameraSettingsViewModelTest, shouldSendAValueAndShowWhatTheCameraUsesThen)
{
    CFakeLiveCamera& camera = GetCamera(COLOR);
    camera.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double) { return SettingValue{.value = 1.99996, .minimum = 0.06, .maximum = 2.0}; });
    camera.SetFollower(CameraSetting::Gain, CameraSetting::Gain, [](double) { return SettingValue{.value = 5.9, .minimum = 0.0, .maximum = 20.8}; });
    ConnectAndSelect(COLOR);

    m_viewModel.SetExposurePosition(1.0, true);
    m_viewModel.SetGain(6.0, true);
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 1000", "Write Gain 6"));
    EXPECT_EQ(GetTexts(), "1000 ms | 5.9 dB | 2장 | 빨강 24 · 파랑 94");
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 5.9);
    EXPECT_EQ(m_viewModel.GetFrameRateMaximum(), 2);

    m_viewModel.SetFrameRate(1, true);
    FinishJobs();
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 1000", "Write Gain 6", "Write FrameRate 1"));
}

TEST_F(CCameraSettingsViewModelTest, shouldFindTheExposureTimeAtAPositionOfItsSlider)
{
    ConnectAndSelect(COLOR);

    for (const auto& [position, value] : EXPOSURE_STOPS)
    {
        const size_t count = GetWrites(COLOR).size();
        m_viewModel.SetExposurePosition(position, true);
        WaitForWrites(COLOR, count + 1);
        EXPECT_DOUBLE_EQ(GetCamera(COLOR).GetValue(CameraSetting::Exposure).value, value) << position;
        EXPECT_NEAR(m_viewModel.GetExposurePosition(), position, 1e-12);
    }
}

TEST_F(CCameraSettingsViewModelTest, shouldNeverSendAnExposureTimeOutsideOfTheRange)
{
    // Rounding would carry the last position over the end of this range, and the camera refuses what lies beyond.
    static constexpr SettingValue RANGE{.value = 10.0, .minimum = 0.011, .maximum = 219.0};
    ASSERT_GT(RANGE.minimum * (RANGE.maximum / RANGE.minimum), RANGE.maximum);
    GetCamera(COLOR).SetValue(CameraSetting::Exposure, RANGE);
    ConnectAndSelect(COLOR);

    m_viewModel.SetExposurePosition(1.0, true);
    FinishJobs();

    EXPECT_DOUBLE_EQ(GetCamera(COLOR).GetValue(CameraSetting::Exposure).value, RANGE.maximum);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraSettingsViewModelTest, shouldTellWhenTheCameraDoesNotTakeAValueAndShowTheOneThatItUses)
{
    GetCamera(COLOR).SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    ConnectAndSelect(COLOR);

    m_viewModel.SetGain(6.0, true);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 6.0);
    FinishJobs();

    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 0.0);
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(GetCamera(COLOR).GetCamera(), CameraSetting::Gain, 0.0))));
}

// A person moves a slider

TEST_F(CCameraSettingsViewModelTest, shouldSendOnlyTheNewestValueWhileTheOneBeforeIsOnItsWay)
{
    ConnectAndSelect(COLOR);
    HoldJobs();

    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(2.0, false);
    m_viewModel.SetGain(3.0, false);
    ReleaseJobs();
    WaitForWrites(COLOR, 2);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 3"));
}

TEST_F(CCameraSettingsViewModelTest, shouldLetTheCameraRestBetweenTwoValuesOfASlider)
{
    std::mutex mutex;
    std::vector<steady_clock::time_point> times;
    GetCamera(COLOR).SetOnWrite([&](CameraSetting, double) {
        const std::scoped_lock lock{mutex};
        times.push_back(steady_clock::now());
    });
    ConnectAndSelect(COLOR);

    m_viewModel.SetGain(1.0, false);
    FinishJobs();
    // The camera has taken the value before, but only just.
    m_viewModel.SetGain(2.0, false);
    m_viewModel.SetGain(3.0, true);
    WaitForWrites(COLOR, 2);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 3"));
    const std::scoped_lock lock{mutex};
    EXPECT_GE(times[1] - times[0], CCameraSettingsViewModel::SEND_INTERVAL);
}

TEST_F(CCameraSettingsViewModelTest, shouldAlwaysSendTheValueAtWhichTheHandLetsGo)
{
    ConnectAndSelect(COLOR);

    m_viewModel.SetGain(1.0, false);
    WaitForWrites(COLOR, 1);
    m_viewModel.SetGain(1.0, true);
    WaitForWrites(COLOR, 2);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 1"));
}

TEST_F(CCameraSettingsViewModelTest, shouldKeepTheSliderUnderTheHandWhileTheTextsTellWhatTheCameraUses)
{
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(3.0, false);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 3.0);
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "0.0 dB");

    FinishJobs();
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 3.0);
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "1.0 dB");

    // Also when the camera has answered and the hand rests.
    GetCamera(COLOR).SetFollower(CameraSetting::Gain, CameraSetting::Gain, [](double) { return SettingValue{.value = 2.9, .minimum = 0.0, .maximum = 20.8}; });
    WaitForWrites(COLOR, 2);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 3.0);
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "2.9 dB");

    m_viewModel.SetGain(3.0, true);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 3.0);
    WaitForWrites(COLOR, 3);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 2.9);
}

TEST_F(CCameraSettingsViewModelTest, shouldNotLetOneSettingWaitForAnother)
{
    ConnectAndSelect(COLOR);
    HoldJobs();

    m_viewModel.SetGain(1.0, true);
    m_viewModel.SetFrameRate(5, true);
    ReleaseJobs();
    // Without the thread of the window, which would have to end a rest.
    WaitForJobs(m_cameraThread);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write FrameRate 5"));
}

TEST_F(CCameraSettingsViewModelTest, shouldSendTheMoveToTheCameraOnWhichItBegan)
{
    GetCamera(GREY).SetValue(CameraSetting::Gain, {.value = 6.0, .minimum = 1.0, .maximum = 24.0});
    Connect(GREY);
    ConnectAndSelect(COLOR);
    m_viewModel.SetGain(2.0, false);

    // For example because a camera has just been connected.
    m_viewModel.SetSelected(GREY);
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "6.0 dB");
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 2.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMinimum(), 0.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMaximum(), 20.8);

    m_viewModel.SetGain(4.0, true);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 6.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGainMaximum(), 24.0);
    WaitForWrites(COLOR, 2);
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 2", "Write Gain 4"));
    EXPECT_THAT(GetWrites(GREY), IsEmpty());

    m_viewModel.SetGain(8.0, true);
    WaitForWrites(GREY, 1);
    EXPECT_THAT(GetWrites(GREY), ElementsAre("Write Gain 8"));
}

TEST_F(CCameraSettingsViewModelTest, shouldUseTheRangeOfTheCameraOnWhichTheMoveBegan)
{
    GetCamera(GREY).SetValue(CameraSetting::Exposure, {.value = 10.0, .minimum = 1.0, .maximum = 100.0});
    Connect(GREY);
    ConnectAndSelect(COLOR);
    m_viewModel.SetExposurePosition(0.2, false);

    m_viewModel.SetSelected(GREY);
    m_viewModel.SetExposurePosition(0.4, true);
    WaitForWrites(COLOR, 2);

    EXPECT_NEAR(GetCamera(COLOR).GetValue(CameraSetting::Exposure).value, 1.0, 1e-12);
    EXPECT_NEAR(m_viewModel.GetExposurePosition(), 0.5, 1e-12);
}

TEST_F(CCameraSettingsViewModelTest, shouldStillSendTheLastValueWhenTheSliderGoesAwayUnderTheHand)
{
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(2.0, false);

    // A hint takes the place of the sliders, and what they tell then is about no camera.
    m_viewModel.SetSelected(UNCHECKED);
    m_viewModel.SetGain(9.0, true);
    ReleaseJobs();
    WaitForWrites(COLOR, 2);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2"));
}

TEST_F(CCameraSettingsViewModelTest, shouldEndTheMoveWhenItsCameraIsLost)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    m_viewModel.SetGain(2.0, false);
    FinishJobs();
    m_viewModel.SetGain(5.0, false);

    Lose(COLOR);
    // QML tells that the hand has gone when the slider is disabled.
    m_viewModel.SetGain(5.0, true);
    ASSERT_TRUE(WaitUntil([this] {
        QCoreApplication::processEvents();
        return m_viewModel.GetGain() == 2.0;
    }));
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 2"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    // The next move is a new one.
    m_viewModel.SetSelected(GREY);
    m_viewModel.SetGain(3.0, false);
    FinishJobs();
    EXPECT_THAT(GetWrites(GREY), ElementsAre("Write Gain 3"));
}

TEST_F(CCameraSettingsViewModelTest, shouldTellAboutAnUnexpectedErrorAndGoOn)
{
    std::atomic<bool> bBroken = true;
    GetCamera(COLOR).SetOnWrite([&bBroken](CameraSetting, double) {
        if (bBroken)
        {
            throw std::runtime_error{"broken"};
        }
    });
    ConnectAndSelect(COLOR);

    m_viewModel.SetGain(6.0, true);
    FinishJobs();
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<UnexpectedError>(FieldsAre(LOG_FILE))));
    EXPECT_THAT(m_logger.GetLines(), Contains("[error] unexpected_error cause=broken"));
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 0.0);

    bBroken = false;
    m_viewModel.SetGain(7.0, true);
    WaitForWrites(COLOR, 2);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 7.0);
}

// The white balance

TEST_F(CCameraSettingsViewModelTest, shouldKeepPresetsOutOfReachFromThePressUntilTheWhiteBalanceIsAdjusted)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    CFakeLiveCamera& camera = GetCamera(COLOR);
    camera.SetBalanceEnds(false);
    ConnectAndSelect(COLOR);
    const auto tryPresets = [this] {
        m_viewModel.LoadPreset(0);
        m_viewModel.SavePreset("another nut");
    };
    std::vector<bool> usable;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::Changed, [this, &usable] { usable.push_back(m_viewModel.CanUsePresets()); });
    HoldJobs();

    m_viewModel.BalanceOnce();
    EXPECT_FALSE(m_viewModel.CanUsePresets());
    EXPECT_FALSE(m_viewModel.IsBalancing());
    EXPECT_TRUE(m_viewModel.CanChange());
    tryPresets();

    FinishJobs();
    EXPECT_TRUE(m_viewModel.IsBalancing());
    EXPECT_FALSE(m_viewModel.CanUsePresets());
    EXPECT_THAT(usable, Each(false));
    tryPresets();
    FinishJobs();
    EXPECT_THAT(GetWrites(COLOR), IsEmpty());
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());

    m_viewModel.StopBalance();
    FinishJobs();
    EXPECT_THAT(camera.GetCalls(), Contains("StopWhiteBalance"));
    EXPECT_FALSE(m_viewModel.IsBalancing());
    EXPECT_TRUE(m_viewModel.CanUsePresets());
}

TEST_F(CCameraSettingsViewModelTest, shouldCountTheTimeForTheWhiteBalanceFromThePress)
{
    GetCamera(COLOR).SetBalanceEnds(false);
    ConnectAndSelect(COLOR);
    const steady_clock::time_point before = steady_clock::now();
    m_viewModel.BalanceOnce();
    const steady_clock::time_point after = steady_clock::now();
    FinishJobs();

    m_roster.Use(COLOR, [&](CCheckedCamera& camera) {
        EXPECT_EQ(camera.PollBalance(before + CCheckedCamera::BALANCE_TIMEOUT - std::chrono::nanoseconds{1}), BalanceProgress::Running);
        EXPECT_EQ(camera.PollBalance(after + CCheckedCamera::BALANCE_TIMEOUT + std::chrono::nanoseconds{1}), BalanceProgress::TimedOut);
    });
}

TEST_F(CCameraSettingsViewModelTest, shouldGiveThePresetsBackWhenTheWhiteBalanceDoesNotStart)
{
    CFakeLiveCamera& camera = GetCamera(COLOR);
    camera.SetTaskResult(CameraTask::StartWhiteBalance, std::unexpected{REFUSED});
    ConnectAndSelect(COLOR);

    m_viewModel.BalanceOnce();
    m_viewModel.BalanceOnce();
    FinishJobs();

    EXPECT_EQ(std::ranges::count(camera.GetCalls(), "StartWhiteBalance"), 1);
    EXPECT_FALSE(m_viewModel.IsBalancing());
    EXPECT_TRUE(m_viewModel.CanUsePresets());
    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<CameraValueNotChanged>(FieldsAre(camera.GetCamera(), CameraSetting::BalanceRed, 24.0))));
}

TEST_F(CCameraSettingsViewModelTest, shouldNotAdjustTheWhiteBalanceOfAGreyCamera)
{
    ConnectAndSelect(GREY);
    const std::vector<std::string> calls = GetCamera(GREY).GetCalls();

    m_viewModel.BalanceOnce();
    EXPECT_TRUE(m_viewModel.CanUsePresets());
    FinishJobs();

    EXPECT_EQ(GetCamera(GREY).GetCalls(), calls);
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraSettingsViewModelTest, shouldLetPresetsBeUsedForAnotherCameraMeanwhile)
{
    GetCamera(COLOR).SetBalanceEnds(false);
    Connect(SAME_MODEL);
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.BalanceOnce();

    m_viewModel.SetSelected(SAME_MODEL);
    EXPECT_TRUE(m_viewModel.CanUsePresets());
    FinishJobs();
    EXPECT_TRUE(m_viewModel.CanUsePresets());
    EXPECT_FALSE(m_viewModel.IsBalancing());

    m_viewModel.SetSelected(COLOR);
    EXPECT_FALSE(m_viewModel.CanUsePresets());
}

// The presets

TEST_F(CCameraSettingsViewModelTest, shouldListThePresetsForTheModelOfTheSelectedCameraInTheOrderOfTheirNames)
{
    StartUpWith({MakePreset("MODEL-5C", "nut 10"), MakePreset("MODEL-1M", "grey"), MakePreset("MODEL-5C", "nut 2"), MakePreset("MODEL-5C", "Bright")});
    EXPECT_EQ(GetPresetNames(), "");
    int iChanges = 0;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::PresetNamesChanged, [&iChanges] { ++iChanges; });

    m_viewModel.SetSelected(COLOR);
    EXPECT_EQ(GetPresetNames(), "Bright, nut 2, nut 10");
    EXPECT_EQ(iChanges, 1);

    // The choice in the list stays when the list does.
    ConnectAndSelect(SAME_MODEL);
    EXPECT_EQ(GetPresetNames(), "Bright, nut 2, nut 10");
    EXPECT_EQ(iChanges, 1);

    m_viewModel.SetSelected(GREY);
    EXPECT_EQ(GetPresetNames(), "grey");
    EXPECT_EQ(iChanges, 2);
}

TEST_F(CCameraSettingsViewModelTest, shouldFindAPresetWithTheSameNameOnlyForTheSameModel)
{
    StartUpWith({MakePreset("MODEL-5C", "metal nut"), MakePreset("MODEL-1M", "grey")});
    m_viewModel.SetSelected(COLOR);

    EXPECT_TRUE(m_viewModel.HasPreset("metal nut"));
    EXPECT_TRUE(m_viewModel.HasPreset("  metal nut\t"));
    EXPECT_FALSE(m_viewModel.HasPreset("metal"));
    EXPECT_FALSE(m_viewModel.HasPreset("grey"));
}

TEST_F(CCameraSettingsViewModelTest, shouldProposeTheNameOfTheCameraForAPreset)
{
    EXPECT_EQ(m_viewModel.GetDefaultPresetName().toStdString(), "");

    m_viewModel.SetSelected(COLOR);
    EXPECT_EQ(m_viewModel.GetDefaultPresetName().toStdString(), "5MP_1");
    // Not in the camera table.
    m_viewModel.SetSelected("SERIAL8");
    EXPECT_EQ(m_viewModel.GetDefaultPresetName().toStdString(), "MODEL-1M (SERIAL8)");
}

TEST_F(CCameraSettingsViewModelTest, shouldTellThatAPresetWasSavedWhenTheListHasIt)
{
    ConnectAndSelect(COLOR);
    std::vector<std::string> listsAtSaving;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::PresetSaved, [&] { listsAtSaving.push_back(GetPresetNames()); });

    m_viewModel.SavePreset(" metal nut ");
    FinishJobs();
    m_viewModel.SavePreset(QStringLiteral("금속 부품"));
    FinishJobs();

    EXPECT_THAT(listsAtSaving, ElementsAre("metal nut", "metal nut, 금속 부품"));
    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), "");
    ASSERT_THAT(m_repository.GetSaves(), SizeIs(2));
    EXPECT_EQ(m_repository.GetSaves()[0][0].GetData().exposureMs, 10.0);
}

TEST_F(CCameraSettingsViewModelTest, shouldTellInTheWindowThatAPresetWasNotSavedUntilTheNextTry)
{
    ConnectAndSelect(COLOR);
    int iSaved = 0;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::PresetSaved, [&iSaved] { ++iSaved; });
    m_repository.SetSaveResult(std::unexpected{"full"});

    m_viewModel.SavePreset("nut");
    FinishJobs();
    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), NOT_SAVED);
    EXPECT_EQ(iSaved, 0);
    EXPECT_EQ(GetPresetNames(), "");
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());

    m_repository.SetSaveResult({});
    HoldJobs();
    m_viewModel.SavePreset("nut");
    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), "");
    FinishJobs();
    EXPECT_EQ(iSaved, 1);
}

TEST_F(CCameraSettingsViewModelTest, shouldTellTheSameWhenTheSavingFailsInAnUnexpectedWay)
{
    ConnectAndSelect(COLOR);
    m_clock.SetOnNow([] { throw std::runtime_error{"broken"}; });

    m_viewModel.SavePreset("nut");
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), NOT_SAVED);
    EXPECT_THAT(m_logger.GetLines(), Contains("[error] unexpected_error cause=broken"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
}

TEST_F(CCameraSettingsViewModelTest, shouldNotSaveAPresetOfACameraThatWasLostMeanwhile)
{
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SavePreset("nut");

    // Before the job begins, and for the second one before the press.
    Lose(COLOR);
    FinishJobs();
    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), NOT_SAVED);
    m_viewModel.SavePreset("nut");
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetSaveErrorText().toStdString(), NOT_SAVED);
    EXPECT_THAT(m_repository.GetSaves(), IsEmpty());
}

TEST_F(CCameraSettingsViewModelTest, shouldSendTheValuesOfThePresetAtAPositionOfTheList)
{
    StartUpWith({MakePreset("MODEL-5C", "nut 10"), MakePreset("MODEL-1M", "grey"), MakePreset("MODEL-5C", "nut 2")});
    ConnectAndSelect(COLOR);

    m_viewModel.LoadPreset(-1);
    m_viewModel.LoadPreset(2);
    m_viewModel.LoadPreset(1);
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Exposure 9.5", "Write Gain 6", "Write FrameRate 3"));
    EXPECT_EQ(GetTexts(), "9.5 ms | 6.0 dB | 3장 | 빨강 24 · 파랑 94");
    EXPECT_THAT(m_logger.GetLines(), Contains("[info] preset_loaded preset=\"nut 10\" camera=5MP_1"));
}

TEST_F(CCameraSettingsViewModelTest, shouldCountLostImagesAnewFromTheTimeAtWhichTheFrameRateIsLowered)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    ConnectAndSelect(COLOR);

    const steady_clock::time_point beforeSlider = steady_clock::now();
    m_viewModel.SetFrameRate(12, true);
    FinishJobs();
    ExpectCountedAnew(m_roster, GetCamera(COLOR), 0, beforeSlider, steady_clock::now());

    const steady_clock::time_point beforePreset = steady_clock::now();
    m_viewModel.LoadPreset(0);
    FinishJobs();
    ExpectCountedAnew(m_roster, GetCamera(COLOR), 2, beforePreset, steady_clock::now());
}

TEST_F(CCameraSettingsViewModelTest, shouldLoadAndSaveAPresetAfterTheLastValueOfASlider)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    ConnectAndSelect(COLOR);
    HoldJobs();

    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(2.0, true);
    m_viewModel.LoadPreset(0);
    m_viewModel.SetGain(3.0, true);
    m_viewModel.SavePreset("after");
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2", "Write Exposure 9.5", "Write Gain 6", "Write FrameRate 3", "Write Gain 3"));
    ASSERT_THAT(m_repository.GetSaves(), SizeIs(1));
    EXPECT_EQ(m_repository.GetSaves()[0].back().GetData().gainDb, 3.0);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 3.0);
}

TEST_F(CCameraSettingsViewModelTest, shouldNotSendAnotherValueBehindTheOneThatAPresetHurriedUp)
{
    HoldWrite(COLOR, 2.0);
    ConnectAndSelect(COLOR);
    m_viewModel.SetGain(1.0, false);
    FinishJobs();

    // During the rest after the first value.
    m_viewModel.SetGain(2.0, true);
    m_viewModel.SavePreset("nut");
    m_viewModel.SetGain(3.0, false);
    PassTheInterval();
    ReleaseWrite();
    WaitForJobs(m_cameraThread);
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2"));

    WaitForWrites(COLOR, 3);
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2", "Write Gain 3"));
}

TEST_F(CCameraSettingsViewModelTest, shouldWaitForBothValuesThatAreOnTheirWayBeforeTheNextOne)
{
    HoldWrite(COLOR, 2.0);
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(2.0, true);
    m_viewModel.SavePreset("nut");
    m_viewModel.SetGain(3.0, false);

    // The first one ends now, and the second one does not.
    ReleaseJobs();
    EXPECT_TRUE(WaitUntil([this] { return GetWrites(COLOR).size() == 2; }));
    PassTheInterval();
    ReleaseWrite();
    WaitForJobs(m_cameraThread);

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2"));
}

TEST_F(CCameraSettingsViewModelTest, shouldTellAboutAnUnexpectedErrorOfAPreset)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    GetCamera(COLOR).SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"broken"}; });
    ConnectAndSelect(COLOR);

    m_viewModel.LoadPreset(0);
    FinishJobs();

    EXPECT_THAT(m_noticeObserver.GetVisible(), Optional(VariantWith<UnexpectedError>(FieldsAre(LOG_FILE))));
}

// A set is captured

TEST_F(CCameraSettingsViewModelTest, shouldLockTheSettingsFromTheRequestOfASetToItsEndAndKeepWhatTheyShow)
{
    ConnectAndSelect(COLOR);
    const std::string sTexts = GetTexts();
    std::vector<std::string> states;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::Changed, [this, &states] { states.push_back(GetState()); });

    RequestSet();
    FinishJobs();
    EXPECT_EQ(GetState(), "values: ");
    EXPECT_EQ(GetTexts(), sTexts);
    EXPECT_THAT(states, ElementsAre("values: "));

    EndSet();
    EXPECT_EQ(GetState(), "values canChange canUsePresets: ");
    EXPECT_EQ(GetTexts(), sTexts);
    EXPECT_THAT(states, ElementsAre("values: ", "values canChange canUsePresets: "));
}

TEST_F(CCameraSettingsViewModelTest, shouldDoNothingToACameraDuringASet)
{
    StartUpWith({MakePreset("MODEL-5C", "nut")});
    ConnectAndSelect(COLOR);
    // Only the screen knows about this set, so the camera would take all that is sent to it.
    m_events.OnCaptureChanged(1);
    QCoreApplication::processEvents();
    const std::vector<std::string> calls = GetCamera(COLOR).GetCalls();

    m_viewModel.SetExposurePosition(0.5, true);
    m_viewModel.SetGain(3.0, false);
    m_viewModel.SetFrameRate(2, true);
    m_viewModel.BalanceOnce();
    m_viewModel.LoadPreset(0);
    FinishJobs();

    EXPECT_EQ(GetCamera(COLOR).GetCalls(), calls);
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 0.0);
}

TEST_F(CCameraSettingsViewModelTest, shouldGoOnWithTheWhiteBalanceDuringASet)
{
    GetCamera(COLOR).SetBalanceEnds(false);
    ConnectAndSelect(COLOR);
    m_viewModel.BalanceOnce();
    FinishJobs();
    m_events.OnCaptureChanged(1);
    QCoreApplication::processEvents();

    m_viewModel.StopBalance();
    FinishJobs();

    EXPECT_THAT(GetCamera(COLOR).GetCalls(), Not(Contains("StopWhiteBalance")));
    EXPECT_TRUE(m_viewModel.IsBalancing());
    EndSet();
    EXPECT_TRUE(m_viewModel.CanChange());
    EXPECT_FALSE(m_viewModel.CanUsePresets());
}

TEST_F(CCameraSettingsViewModelTest, shouldSendEveryWaitingValueOfEveryCameraBeforeASet)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SetGain(2.0, true);
    m_viewModel.SetFrameRate(5, false);
    m_viewModel.SetFrameRate(6, true);
    m_viewModel.SetSelected(GREY);
    m_viewModel.SetGain(3.0, false);
    m_viewModel.SetGain(4.0, true);

    m_viewModel.SendWaiting();
    RequestSet();
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write FrameRate 5", "Write Gain 2", "Write FrameRate 6"));
    EXPECT_THAT(GetWrites(GREY), ElementsAre("Write Gain 3", "Write Gain 4"));
}

TEST_F(CCameraSettingsViewModelTest, shouldSendAValueThatWaitsForTheRestOfTheCameraBeforeASet)
{
    ConnectAndSelect(COLOR);
    m_viewModel.SetGain(1.0, false);
    FinishJobs();
    m_viewModel.SetGain(2.0, true);

    m_viewModel.SendWaiting();
    RequestSet();
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2"));
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "2.0 dB");
}

TEST_F(CCameraSettingsViewModelTest, shouldSendNothingWhenNoValueWaits)
{
    ConnectAndSelect(COLOR);
    m_viewModel.SendWaiting();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SendWaiting();
    FinishJobs();
    m_viewModel.SendWaiting();
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1"));
}

TEST_F(CCameraSettingsViewModelTest, shouldKeepAValueThatCameTooLateForASetUntilItsEnd)
{
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SetGain(1.0, false);
    m_viewModel.SendWaiting();
    RequestSet();
    // The hand is still on the slider, because the press came from the keyboard.
    m_viewModel.SetGain(2.0, false);
    FinishJobs();
    // QML tells that the hand has gone when the slider is disabled.
    m_viewModel.SetGain(2.0, true);

    PassTheInterval();
    FinishJobs();
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1"));
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 2.0);
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "1.0 dB");

    EndSet();
    FinishJobs();
    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 1", "Write Gain 2"));
    EXPECT_EQ(m_viewModel.GetGainText().toStdString(), "2.0 dB");
}

TEST_F(CCameraSettingsViewModelTest, shouldSendAValueAgainThatReachedTheCameraThreadBehindTheRequestOfASet)
{
    ConnectAndSelect(COLOR);
    HoldJobs();
    m_viewModel.SendWaiting();
    RequestSet();
    m_viewModel.SetGain(2.0, true);
    FinishJobs();
    EXPECT_THAT(GetWrites(COLOR), IsEmpty());
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 2.0);

    EndSet();
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 2"));
    EXPECT_DOUBLE_EQ(m_viewModel.GetGain(), 2.0);
}

TEST_F(CCameraSettingsViewModelTest, shouldSendALateValueToItsCameraWhenAnotherOneWasSelectedDuringTheSet)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    HoldJobs();
    RequestSet();
    m_viewModel.SetGain(2.0, true);
    FinishJobs();

    m_viewModel.SetSelected(GREY);
    EndSet();
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 2"));
    EXPECT_THAT(GetWrites(GREY), IsEmpty());
}

TEST_F(CCameraSettingsViewModelTest, shouldEndTheMoveWhenASetBegins)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    m_viewModel.SetGain(2.0, false);
    RequestSet();
    FinishJobs();
    EndSet();

    // The next move is a new one.
    m_viewModel.SetSelected(GREY);
    m_viewModel.SetGain(3.0, false);
    FinishJobs();

    EXPECT_THAT(GetWrites(COLOR), ElementsAre("Write Gain 2"));
    EXPECT_THAT(GetWrites(GREY), ElementsAre("Write Gain 3"));
}

// The brightness

/** @brief Make the brightness of an image of a camera, of whose pixels some are as bright as they can be and the others black. */
static CameraBrightness MakeBrightness(const std::string& sSerialNumber, double clippedShare)
{
    CameraBrightness brightness{.sSerialNumber = sSerialNumber, .brightness = {.shares = {}, .clippedShare = clippedShare}};
    brightness.brightness.shares.front() = 1.0 - clippedShare;
    brightness.brightness.shares.back() = clippedShare;
    return brightness;
}

TEST_F(CCameraSettingsViewModelTest, shouldShowTheBrightnessOfTheSelectedCamera)
{
    ConnectAndSelect(COLOR);
    EXPECT_THAT(m_viewModel.GetHistogram(), IsEmpty());
    EXPECT_EQ(m_viewModel.GetClippedText().toStdString(), "");

    m_events.OnBrightness(MakeBrightness(COLOR, 0.25));
    QCoreApplication::processEvents();

    const QList<double> histogram = m_viewModel.GetHistogram();
    ASSERT_THAT(histogram, SizeIs(64));
    EXPECT_DOUBLE_EQ(histogram.front(), 0.75);
    EXPECT_DOUBLE_EQ(histogram[1], 0.0);
    EXPECT_DOUBLE_EQ(histogram.back(), 0.25);
    EXPECT_EQ(m_viewModel.GetClippedText().toStdString(), "25.0%");
    EXPECT_TRUE(m_viewModel.IsClippedHigh());

    m_events.OnBrightness(std::nullopt);
    QCoreApplication::processEvents();
    EXPECT_THAT(m_viewModel.GetHistogram(), IsEmpty());
    EXPECT_FALSE(m_viewModel.IsClippedHigh());
}

TEST_F(CCameraSettingsViewModelTest, shouldWarnWhenMoreThanOnePercentIsAsBrightAsItCanBe)
{
    ConnectAndSelect(COLOR);
    const auto show = [this](double clippedShare) {
        m_events.OnBrightness(MakeBrightness(COLOR, clippedShare));
        QCoreApplication::processEvents();
        return m_viewModel.GetClippedText().toStdString() + (m_viewModel.IsClippedHigh() ? " high" : "");
    };

    EXPECT_EQ(show(0.0), "0.0%");
    EXPECT_EQ(show(0.01), "1.0%");
    EXPECT_EQ(show(0.0116), "1.2% high");
}

TEST_F(CCameraSettingsViewModelTest, shouldNotShowTheBrightnessOfAnotherCamera)
{
    Connect(GREY);
    ConnectAndSelect(COLOR);
    m_events.OnBrightness(MakeBrightness(COLOR, 0.0));
    QCoreApplication::processEvents();
    int iChanges = 0;
    QObject::connect(&m_viewModel, &CCameraSettingsViewModel::HistogramChanged, [&iChanges] { ++iChanges; });

    m_viewModel.SetSelected(GREY);
    EXPECT_THAT(m_viewModel.GetHistogram(), IsEmpty());
    EXPECT_GE(iChanges, 1);

    // One that was measured just before the selection changed.
    m_events.OnBrightness(MakeBrightness(COLOR, 0.0));
    QCoreApplication::processEvents();
    EXPECT_THAT(m_viewModel.GetHistogram(), IsEmpty());

    m_events.OnBrightness(MakeBrightness(GREY, 0.0));
    QCoreApplication::processEvents();
    EXPECT_THAT(m_viewModel.GetHistogram(), SizeIs(64));
}

TEST_F(CCameraSettingsViewModelTest, shouldShowNoBrightnessUnlessTheCameraIsConnected)
{
    ConnectAndSelect(COLOR);
    m_events.OnBrightness(MakeBrightness(COLOR, 0.0));
    QCoreApplication::processEvents();

    Lose(COLOR);

    EXPECT_THAT(m_viewModel.GetHistogram(), IsEmpty());
}

// QML

TEST(CameraSettingsViewModelTest, shouldHaveThePropertiesOfTheDesignWithTheirTypes)
{
    const QMetaObject& type = CCameraSettingsViewModel::staticMetaObject;
    std::vector<std::string> properties;
    for (int iProperty = type.propertyOffset(); iProperty < type.propertyCount(); ++iProperty)
    {
        properties.push_back(std::format("{}: {}", type.property(iProperty).name(), type.property(iProperty).typeName()));
    }

    EXPECT_THAT(properties, ElementsAre("kind: QString", "hintText: QString", "canChange: bool", "canUsePresets: bool", "exposureText: QString", "gainText: QString", "frameRateText: QString", "balanceText: QString", "exposurePosition: double", "gain: double", "gainMinimum: double", "gainMaximum: double", "frameRate: int", "frameRateMaximum: int", "color: bool", "balancing: bool", "histogram: QList<double>", "clippedText: QString", "clippedHigh: bool", "presetNames: QStringList", "defaultPresetName: QString", "saveErrorText: QString"));
}

/** @brief A window with the view model, which gets to know only what a signal tells it. */
class CCameraSettingsViewModelQmlTest : public CCameraSettingsViewModelTest
{
protected:
    CCameraSettingsViewModelQmlTest()
        : m_pComponent{MakeComponent(m_engine, R"(QtObject {
        required property CameraSettingsViewModel settings
        readonly property string line: [settings.kind, settings.canChange, settings.exposureText, settings.exposurePosition.toFixed(2), settings.gain, settings.gainMaximum, settings.frameRate, settings.color].join(" | ")
        readonly property string brightness: `${settings.histogram.length} bins, ${settings.clippedText}`
        readonly property string presets: settings.presetNames.join(", ")
        readonly property string hint: settings.hintText
        readonly property string exposure: settings.exposureText
        readonly property real gain: settings.gain
        readonly property bool presetsUsable: settings.canUsePresets
        readonly property string proposedName: settings.defaultPresetName
        readonly property string saveError: settings.saveErrorText
        property int saved: 0
        Component.onCompleted: settings.PresetSaved.connect(() => saved++)
        function change() {
            settings.SetExposurePosition(0.4, true)
            settings.SetGain(1.5, true)
            settings.SetFrameRate(7, true)
        }
        function save(): bool {
            settings.SavePreset("nut")
            return settings.HasPreset("nut")
        }
    })")},
          m_pWindow{m_pComponent->createWithInitialProperties({{"settings", QVariant::fromValue(&m_viewModel)}})}
    {
    }

    void SetUp() override
    {
        ASSERT_NE(m_pWindow, nullptr) << m_pComponent->errorString().toStdString();
    }

    /** @brief Read what the window shows in one of its properties. */
    [[nodiscard]] std::string Read(const char* pszProperty) const
    {
        return m_pWindow->property(pszProperty).toString().toStdString();
    }

    QQmlEngine m_engine;
    const std::unique_ptr<QQmlComponent> m_pComponent;
    const std::unique_ptr<QObject> m_pWindow;
};

TEST_F(CCameraSettingsViewModelQmlTest, shouldFollowTheCamera)
{
    EXPECT_THAT(Read("line"), StartsWith("hint | false |"));

    ConnectAndSelect(COLOR);
    m_events.OnBrightness(MakeBrightness(COLOR, 0.0));
    ASSERT_TRUE(QMetaObject::invokeMethod(m_pWindow.get(), "change"));
    FinishJobs();
    EXPECT_EQ(Read("line"), "values | true | 1 ms | 0.40 | 1.5 | 20.8 | 7 | true");
    EXPECT_EQ(Read("brightness"), "64 bins, 0.0%");

    bool bExists = true;
    ASSERT_TRUE(QMetaObject::invokeMethod(m_pWindow.get(), "save", qReturnArg(bExists)));
    EXPECT_FALSE(bExists);
    FinishJobs();
    EXPECT_EQ(Read("presets"), "nut");
    EXPECT_EQ(Read("saved"), "1");
}

TEST_F(CCameraSettingsViewModelQmlTest, shouldShowAnotherStateAnotherCameraAndAnotherValueAtOnce)
{
    ConnectAndSelect(COLOR);
    EXPECT_EQ(Read("proposedName"), "5MP_1");
    TellExposure({.value = 12.5, .minimum = 0.01, .maximum = 16'000.0});
    EXPECT_EQ(Read("exposure"), "12.5 ms");

    Lend(COLOR);
    EXPECT_EQ(Read("hint"), INSPECTING_HINT);

    m_viewModel.SetSelected(GREY);
    EXPECT_EQ(Read("proposedName"), "1MP_1");
}

TEST_F(CCameraSettingsViewModelQmlTest, shouldMoveTheSliderBackWhenTheCameraRefusesItsValue)
{
    GetCamera(COLOR).SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    ConnectAndSelect(COLOR);
    HoldJobs();

    m_viewModel.SetGain(6.0, true);
    EXPECT_EQ(Read("gain"), "6");

    FinishJobs();
    EXPECT_EQ(Read("gain"), "0");
}

TEST_F(CCameraSettingsViewModelQmlTest, shouldGiveThePresetsBackWhenTheWhiteBalanceDoesNotStart)
{
    GetCamera(COLOR).SetTaskResult(CameraTask::StartWhiteBalance, std::unexpected{REFUSED});
    ConnectAndSelect(COLOR);
    EXPECT_EQ(Read("presetsUsable"), "true");
    HoldJobs();

    m_viewModel.BalanceOnce();
    EXPECT_EQ(Read("presetsUsable"), "false");

    FinishJobs();
    EXPECT_EQ(Read("presetsUsable"), "true");
}

TEST_F(CCameraSettingsViewModelQmlTest, shouldLockTheSettingsDuringASet)
{
    ConnectAndSelect(COLOR);
    const std::string sLine = Read("line");

    RequestSet();
    FinishJobs();
    EXPECT_THAT(Read("line"), StartsWith("values | false | 10 ms |"));
    EXPECT_EQ(Read("presetsUsable"), "false");

    EndSet();
    EXPECT_EQ(Read("line"), sLine);
    EXPECT_EQ(Read("presetsUsable"), "true");
}

TEST_F(CCameraSettingsViewModelQmlTest, shouldShowThatAPresetWasNotSavedUntilTheNextTry)
{
    ConnectAndSelect(COLOR);
    m_repository.SetSaveResult(std::unexpected{"full"});

    m_viewModel.SavePreset("nut");
    FinishJobs();
    EXPECT_EQ(Read("saveError"), NOT_SAVED);

    HoldJobs();
    m_viewModel.SavePreset("nut");
    EXPECT_EQ(Read("saveError"), "");
}

TEST(CameraSettingsViewModelTest, shouldBeMadeOnlyInCpp)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "CameraSettingsViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
