#include "CameraDeskViewModel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <functional>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

#include <QByteArray>
#include <QCoreApplication>
#include <QMetaObject>
#include <QModelIndex>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraEvents.h"
#include "CameraLink.h"
#include "CameraListModel.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraNoticeViewModel.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CameraSearch.h"
#include "CameraSettings.h"
#include "CameraSettingsViewModel.h"
#include "CameraTuning.h"
#include "CameraViewModel.h"
#include "CameraWatch.h"
#include "CheckedCamera.h"
#include "FakeCameraNetwork.h"
#include "FakeClock.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakePresetRepository.h"
#include "FakeSettingsRepository.h"
#include "FrameRouter.h"
#include "ICameraWatchObserver.h"
#include "JobThread.h"
#include "LocalTime.h"
#include "LostImages.h"
#include "NetworkSurvey.h"
#include "NoticeViewModel.h"
#include "PresetShelf.h"
#include "ScreenTestTools.h"
#include "SettingsKeeper.h"
#include "SharedCameraGateway.h"
#include "VideoCellModel.h"
#include "WaitUntil.h"

using std::chrono::steady_clock;
using testing::Contains;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::StartsWith;

static const std::string LOG_FILE = "/logs/2026-12-30-01.log";
static const std::string UNEXPECTED_ERROR = "예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: " + LOG_FILE;
static const std::string PRESETS_UNREADABLE = "저장한 카메라 설정을 읽지 못했습니다. 설정을 다시 저장해 주세요.";

static const std::string FIRST = "SERIAL1";  // 1MP_1, the first line of the list
static const std::string SECOND = "SERIAL2"; // 1MP_2
static const std::string THIRD = "SERIAL3";  // 5MP_1

/**
 * @brief Keeps a job thread busy, after its jobs so far have ended, so that no job posted later begins.
 */
class CBusyThread final
{
public:
    /**
     * @param jobThread Thread to keep busy.
     */
    explicit CBusyThread(CJobThread& jobThread)
    {
        const std::shared_ptr<std::latch> pBegun = std::make_shared<std::latch>(1);
        const CJobThread::Job job = [pBegun, pBusy = m_pBusy](std::stop_token) {
            pBegun->count_down();
            pBusy->wait(true);
        };
        jobThread.Post(job, [] {});
        pBegun->wait();
    }

    ~CBusyThread()
    {
        End();
    }

    CBusyThread(const CBusyThread&) = delete;
    CBusyThread& operator=(const CBusyThread&) = delete;
    CBusyThread(CBusyThread&&) = delete;
    CBusyThread& operator=(CBusyThread&&) = delete;

    /** @brief Let the jobs begin that were posted meanwhile. */
    void End()
    {
        *m_pBusy = false;
        m_pBusy->notify_all();
    }

private:
    const std::shared_ptr<std::atomic<bool>> m_pBusy = std::make_shared<std::atomic<bool>>(true); // The job may look at it after this object is gone.
};

/**
 * @brief An observer that fails in a way that nobody expects the first time that the program tells it something.
 */
class CBrokenOnceObserver final : public ICameraWatchObserver
{
public:
    /**
     * @brief Tell how often the program looked at the cameras.
     * @return Number of calls, with the one that failed.
     */
    [[nodiscard]] int GetLookCount() const
    {
        return m_iLooks;
    }

    void OnStats(const std::vector<CameraStats>&, const std::vector<PortLoad>&) override
    {
        if (++m_iLooks == 1)
        {
            throw std::runtime_error{"broken"};
        }
    }

    void OnBrightness(const std::optional<CameraBrightness>&) override
    {
    }

private:
    std::atomic<int> m_iLooks = 0;
};

/** @brief The program after a search has found its nine cameras, none of which is connected. Nothing happens on its own before `StartUp`. */
class CCameraDeskViewModelTest : public testing::Test
{
protected:
    CCameraDeskViewModelTest()
    {
        FindCameras();
    }

    void TearDown() override
    {
        // The jobs use the other members, so they end first, as in the program.
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
        m_cameraThread.Shutdown();
        m_linkThread.Shutdown();
    }

    /** @brief Wait until the jobs of a thread have ended that were posted so far, and the screen shows what they told. */
    static void FinishJobs(CJobThread& jobThread)
    {
        WaitForJobs(jobThread);
        QCoreApplication::processEvents();
    }

    /** @brief Let the program go on until something is true. */
    static void RunUntil(const std::function<bool()>& isTrue)
    {
        EXPECT_TRUE(WaitUntil([&isTrue] {
            QCoreApplication::processEvents();
            return isTrue();
        }));
    }

    /** @brief Let the program go on for so long that its regular work is due several times. */
    static void RunForSomeIntervals()
    {
        const steady_clock::time_point end = steady_clock::now() + 4 * CCameraDeskViewModel::WORK_INTERVAL;
        RunUntil([end] { return steady_clock::now() >= end; });
    }

    void FindCameras()
    {
        m_cameras.Find();
        FinishJobs(m_searchThread);
    }

    /** @brief Look at a line of the list as QML does. */
    [[nodiscard]] std::string GetField(const std::string& sSerialNumber, const QByteArray& role) const
    {
        const auto read = [this](int iRow, const QByteArray& name) { return m_list.index(iRow).data(m_list.roleNames().key(name)).toString().toStdString(); };
        for (int iRow = 0; iRow < m_list.rowCount(); ++iRow)
        {
            if (read(iRow, "serial") == sSerialNumber)
            {
                return read(iRow, role);
            }
        }

        return "no line";
    }

    [[nodiscard]] std::string GetStatus(const std::string& sSerialNumber) const
    {
        return GetField(sSerialNumber, "statusKind");
    }

    /** @brief Check a camera and wait until its images arrive. */
    void Connect(const std::string& sSerialNumber)
    {
        m_viewModel.Check(QString::fromStdString(sSerialNumber), true);
        RunUntil([&] { return GetStatus(sSerialNumber) == "connected"; });
    }

    void Select(const std::string& sSerialNumber)
    {
        m_viewModel.Select(QString::fromStdString(sSerialNumber));
    }

    /** @brief Let a connected camera be lost. */
    void Lose(const std::string& sSerialNumber, steady_clock::time_point lostAt)
    {
        ASSERT_TRUE(m_roster.Use(sSerialNumber, [&](CCheckedCamera&) { m_roster.MarkLost(sSerialNumber, lostAt); }));
        QCoreApplication::processEvents();
    }

    /** @brief Show a notice as a job does. */
    void Show(const CameraNotice& notice)
    {
        m_notices.ShowLogged(notice);
        QCoreApplication::processEvents();
    }

    [[nodiscard]] std::string GetSelected() const
    {
        return m_viewModel.GetSelectedSerial().toStdString();
    }

    /** @brief Tell whose settings are on the screen. */
    [[nodiscard]] std::string GetNameInSettings() const
    {
        return m_settings.GetDefaultPresetName().toStdString();
    }

    [[nodiscard]] std::string GetStatusText() const
    {
        return m_viewModel.GetStatusText().toStdString();
    }

    [[nodiscard]] std::string GetConnectedText() const
    {
        return m_viewModel.GetConnectedText().toStdString();
    }

    [[nodiscard]] std::string GetNotice() const
    {
        return m_notice.GetText().toStdString();
    }

    /** @brief Write what the tool bar shows of the ports, one line for each. */
    [[nodiscard]] std::vector<std::string> GetPortLoads() const
    {
        std::vector<std::string> lines;
        for (const QVariant& port : m_viewModel.GetPortLoads())
        {
            const QVariantMap values = port.toMap();
            lines.push_back(std::format("{} | {:.3f}{}{}", values["text"].toString().toStdString(), values["share"].toDouble(), values["high"].toBool() ? " high" : "", values["limited"].toBool() ? " limited" : ""));
        }

        return lines;
    }

    [[nodiscard]] CameraDescriptor GetDescriptor(const std::string& sSerialNumber)
    {
        return m_network.GetCamera(sSerialNumber).GetCamera();
    }

    // Declared in the order of the program.
    CFakeLogger m_logger;
    CFakeCameraNetwork m_network;
    CCameraEvents m_events;
    CFrameRouter m_frames;
    CCameraRoster m_roster{m_events};
    CCameraNoticeBoard m_notices{m_events, m_logger};
    CFakePresetRepository m_presetRepository;
    CPresetShelf m_shelf{m_presetRepository};
    CFakeClock m_clock{LocalTime{.iYear = 2026, .iMonth = 12, .iDay = 30, .iHour = 9, .iMinute = 5, .iSecond = 0, .iUtcOffsetMinutes = 540}};
    CSharedCameraGateway m_gateway{m_network, m_roster, m_notices, m_logger};
    CCameraSearch m_search{m_gateway, m_logger};
    CCameraLink m_link{m_roster, m_notices, m_network, {.settings = m_events, .frames = m_frames}, m_logger};
    CCameraTuning m_tuning{m_roster, m_shelf, m_notices, m_clock, m_logger};
    CCameraWatch m_watch{m_roster, m_notices, m_events};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settingsKeeper{m_settingsRepository, m_logger};
    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger};
    CJobThread m_cameraThread{m_logger};
    CJobThread m_linkThread{m_logger};
    CNoticeViewModel m_inspectionNotice;
    CCameraViewModel m_cameras{m_jobThread, m_searchThread, {.pSearch = &m_search, .settings = m_settingsKeeper}, m_inspectionNotice, LOG_FILE};
    CCameraListModel m_list{m_events};
    CVideoCellModel m_cells{m_events, m_frames};
    CCameraSettingsViewModel m_settings{m_cameraThread, m_tuning, m_notices, m_events, LOG_FILE};
    CCameraNoticeViewModel m_notice{m_events};
    CCameraDeskViewModel m_viewModel{
        m_cameraThread,
        m_linkThread,
        {.link = m_link, .roster = m_roster, .watch = m_watch, .tuning = m_tuning, .notices = m_notices},
        {.events = m_events, .cameras = m_cameras, .list = m_list, .cells = m_cells, .settings = m_settings, .notice = m_notice, .frames = m_frames},
        LOG_FILE,
    };
};

// The checks

TEST_F(CCameraDeskViewModelTest, shouldConnectACheckedCameraAndDisconnectItWithoutTheCheck)
{
    CBusyThread busyBeforeCheck{m_cameraThread};
    m_viewModel.Check(QString::fromStdString(FIRST), true);
    QCoreApplication::processEvents();
    // The window only asks for the change, which the camera thread makes.
    EXPECT_EQ(GetStatus(FIRST), "found");
    busyBeforeCheck.End();
    RunUntil([this] { return GetStatus(FIRST) == "connected"; });
    EXPECT_TRUE(m_network.GetCamera(FIRST).IsConnected());

    CBusyThread busyBeforeUncheck{m_cameraThread};
    m_viewModel.Check(QString::fromStdString(FIRST), false);
    QCoreApplication::processEvents();
    EXPECT_EQ(GetStatus(FIRST), "connected");
    busyBeforeUncheck.End();
    RunUntil([this] { return !m_network.GetCamera(FIRST).IsConnected(); });
    EXPECT_EQ(GetStatus(FIRST), "found");
}

TEST_F(CCameraDeskViewModelTest, shouldConnectEveryCameraThatIsCheckedWhileTheLinkThreadIsBusy)
{
    CBusyThread busyLink{m_linkThread};

    m_viewModel.Check(QString::fromStdString(THIRD), true);
    m_viewModel.Check(QString::fromStdString(FIRST), true);
    FinishJobs(m_cameraThread);
    m_viewModel.Check(QString::fromStdString(SECOND), true);
    FinishJobs(m_cameraThread);
    EXPECT_EQ(GetStatus(SECOND), "connecting");

    busyLink.End();
    RunUntil([this] { return GetConnectedText() == "3대"; });
    // The cameras are connected in the order of the checks, and the last one is selected.
    EXPECT_EQ(GetSelected(), SECOND);
}

TEST_F(CCameraDeskViewModelTest, shouldConnectACameraThatIsCheckedWhileAnotherOneConnects)
{
    std::atomic<bool> bConnecting = false;
    std::atomic<bool> bHeld = true;
    m_network.GetCamera(FIRST).SetOnOpen([&](const std::stop_token&) {
        bConnecting = true;
        bHeld.wait(true);
    });
    m_viewModel.Check(QString::fromStdString(FIRST), true);
    RunUntil([&bConnecting] { return bConnecting.load(); });

    m_viewModel.Check(QString::fromStdString(SECOND), true);
    FinishJobs(m_cameraThread);
    EXPECT_EQ(GetStatus(SECOND), "connecting");

    bHeld = false;
    bHeld.notify_all();
    RunUntil([this] { return GetStatus(SECOND) == "connected"; });
}

TEST_F(CCameraDeskViewModelTest, shouldConnectACameraThatWasCheckedDuringAJobThatLeftNothingMoreToDo)
{
    std::atomic<bool> bConnecting = false;
    std::atomic<bool> bHeld = true;
    // A job that fails tells nothing about what comes next, as one that had looked at the list before the check.
    m_network.GetCamera(FIRST).SetOnOpen([&](const std::stop_token&) {
        bConnecting = true;
        bHeld.wait(true);
        throw std::runtime_error{"broken"};
    });
    m_viewModel.Check(QString::fromStdString(FIRST), true);
    RunUntil([&bConnecting] { return bConnecting.load(); });

    m_viewModel.Check(QString::fromStdString(SECOND), true);
    FinishJobs(m_cameraThread);

    bHeld = false;
    bHeld.notify_all();
    RunUntil([this] { return GetStatus(SECOND) == "connected"; });
}

// The selected camera

TEST_F(CCameraDeskViewModelTest, shouldFollowTheListWhichSelectsACameraThatWasConnected)
{
    EXPECT_EQ(GetSelected(), "");

    Connect(FIRST);
    EXPECT_EQ(GetSelected(), FIRST);
    Connect(SECOND);
    EXPECT_EQ(GetSelected(), SECOND);
    EXPECT_EQ(GetNameInSettings(), "1MP_2");

    // Then the first one with a check is selected, and after the last one none.
    m_viewModel.Check(QString::fromStdString(SECOND), false);
    FinishJobs(m_cameraThread);
    EXPECT_EQ(GetSelected(), FIRST);
    EXPECT_EQ(GetNameInSettings(), "1MP_1");
    m_viewModel.Check(QString::fromStdString(FIRST), false);
    FinishJobs(m_cameraThread);
    EXPECT_EQ(GetSelected(), "");
    EXPECT_EQ(GetNameInSettings(), "");
}

TEST_F(CCameraDeskViewModelTest, shouldSelectACameraAtOnceAndKeepItWhenTheListIsOlder)
{
    Connect(FIRST);
    CBusyThread busyCamera{m_cameraThread};

    Select(SECOND);
    EXPECT_EQ(GetSelected(), SECOND);
    EXPECT_EQ(GetNameInSettings(), "1MP_2");

    // This list still has the first camera as the selected one.
    Lose(FIRST, steady_clock::now());
    EXPECT_EQ(GetStatus(FIRST), "lost");
    EXPECT_EQ(GetSelected(), SECOND);
    EXPECT_EQ(GetNameInSettings(), "1MP_2");

    busyCamera.End();
    FinishJobs(m_cameraThread);
    EXPECT_EQ(m_roster.GetSelected(), SECOND);
    EXPECT_EQ(GetSelected(), SECOND);
}

TEST_F(CCameraDeskViewModelTest, shouldShowTheLastOfTwoClicksAllTheTime)
{
    Select(FIRST);
    CBusyThread busyCamera{m_cameraThread};
    Select(SECOND);

    // The list has only heard of the first click.
    QCoreApplication::processEvents();
    EXPECT_EQ(m_roster.GetSelected(), FIRST);
    EXPECT_EQ(GetSelected(), SECOND);

    busyCamera.End();
    FinishJobs(m_cameraThread);
    EXPECT_EQ(m_roster.GetSelected(), SECOND);
    EXPECT_EQ(GetSelected(), SECOND);
}

TEST_F(CCameraDeskViewModelTest, shouldFollowTheListAgainAfterAClick)
{
    Select(THIRD);
    FinishJobs(m_cameraThread);

    Connect(FIRST);

    EXPECT_EQ(GetSelected(), FIRST);
}

TEST_F(CCameraDeskViewModelTest, shouldShowWhatTheListSelectedMeanwhileWhenItNoLongerHasTheCameraOfTheClick)
{
    Connect(FIRST);
    CBusyThread busyCamera{m_cameraThread};
    Select(THIRD);

    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    std::erase_if(survey.cameras, [](const FoundCamera& found) { return found.camera.sSerialNumber == THIRD; });
    m_network.SetFindResult(survey);
    FindCameras();
    EXPECT_EQ(GetSelected(), THIRD);

    busyCamera.End();
    FinishJobs(m_cameraThread);
    EXPECT_EQ(GetSelected(), FIRST);
    EXPECT_EQ(GetNameInSettings(), "1MP_1");
}

// The status line and the tool bar

TEST_F(CCameraDeskViewModelTest, shouldTellThatASearchRuns)
{
    CBusyThread busySearch{m_searchThread};
    EXPECT_TRUE(m_viewModel.CanFind());
    EXPECT_EQ(GetField(FIRST, "checkable"), "true");

    m_cameras.Find();
    EXPECT_EQ(GetStatusText(), "카메라를 찾는 중");
    EXPECT_FALSE(m_viewModel.CanFind());
    EXPECT_EQ(GetField(FIRST, "checkable"), "false");

    busySearch.End();
    FinishJobs(m_searchThread);
    EXPECT_EQ(GetStatusText(), "카메라 9대를 찾음 · 연결한 카메라 없음");
    EXPECT_TRUE(m_viewModel.CanFind());
    EXPECT_EQ(GetField(FIRST, "checkable"), "true");
}

TEST_F(CCameraDeskViewModelTest, shouldTellThatThereIsNoCamera)
{
    m_network.SetFindResult(NetworkSurvey{});

    FindCameras();

    EXPECT_EQ(GetStatusText(), "카메라를 찾지 못함");
    EXPECT_EQ(GetConnectedText(), "0대");
}

TEST_F(CCameraDeskViewModelTest, shouldCountOnlyTheCamerasThatSendImagesToThisWorkspace)
{
    EXPECT_EQ(GetConnectedText(), "0대");
    Connect(FIRST);
    Connect(SECOND);
    Connect(THIRD);
    EXPECT_EQ(GetStatusText(), "카메라 3대의 영상을 보는 중");
    EXPECT_EQ(GetConnectedText(), "3대");

    Lose(FIRST, steady_clock::now());
    EXPECT_EQ(GetConnectedText(), "2대");

    ASSERT_TRUE(m_roster.Lend(SECOND, steady_clock::now(), {}));
    QCoreApplication::processEvents();
    EXPECT_EQ(GetStatusText(), "카메라 1대의 영상을 보는 중");
    EXPECT_EQ(GetConnectedText(), "1대");

    Lose(THIRD, steady_clock::now());
    EXPECT_EQ(GetStatusText(), "카메라 9대를 찾음 · 연결한 카메라 없음");
    m_roster.Return(SECOND, steady_clock::now());
}

TEST_F(CCameraDeskViewModelTest, shouldShowHowMuchOfItsLinkEachPortCarries)
{
    EXPECT_THAT(GetPortLoads(), IsEmpty());

    m_events.OnStats({}, {{.iPortNumber = 1, .megabitsPerSecond = 372.6, .limitMegabitsPerSecond = 1000.0}, {.iPortNumber = 2, .megabitsPerSecond = 149.3, .limitMegabitsPerSecond = std::nullopt}});
    QCoreApplication::processEvents();
    EXPECT_THAT(GetPortLoads(), ElementsAre("포트 1 · 373 / 1000 Mbps | 0.373 limited", "포트 2 · 149 Mbps | 0.000"));

    m_events.OnStats({}, {});
    QCoreApplication::processEvents();
    EXPECT_THAT(GetPortLoads(), IsEmpty());
}

TEST_F(CCameraDeskViewModelTest, shouldMarkAPortThatCarriesMoreThan85PercentOfItsLink)
{
    m_events.OnStats({}, {{.iPortNumber = 1, .megabitsPerSecond = 850.0, .limitMegabitsPerSecond = 1000.0}, {.iPortNumber = 2, .megabitsPerSecond = 850.1, .limitMegabitsPerSecond = 1000.0}, {.iPortNumber = 3, .megabitsPerSecond = 2600.0, .limitMegabitsPerSecond = 2500.0}});
    QCoreApplication::processEvents();

    EXPECT_THAT(GetPortLoads(), ElementsAre("포트 1 · 850 / 1000 Mbps | 0.850 limited", "포트 2 · 850 / 1000 Mbps | 0.850 high limited", "포트 3 · 2600 / 2500 Mbps | 1.000 high limited"));
}

TEST_F(CCameraDeskViewModelTest, shouldTellOfThePortsOnlyWhenTheyShowSomethingElse)
{
    int iChanges = 0;
    QObject::connect(&m_viewModel, &CCameraDeskViewModel::PortLoadsChanged, [&iChanges] { ++iChanges; });
    const auto tell = [this](double megabitsPerSecond) {
        m_events.OnStats({}, {{.iPortNumber = 1, .megabitsPerSecond = megabitsPerSecond, .limitMegabitsPerSecond = 1000.0}});
        QCoreApplication::processEvents();
    };

    tell(373.0);
    tell(373.0);
    EXPECT_EQ(iChanges, 1);

    tell(400.0);
    EXPECT_EQ(iChanges, 2);
}

// The buttons of the notices

TEST_F(CCameraDeskViewModelTest, shouldRemoveANoticeAtOnceWhenItsButtonIsPressed)
{
    const CBusyThread busyCamera{m_cameraThread};
    Show(CameraLost{.camera = GetDescriptor(FIRST)});

    m_notice.InvokeAction();

    // This notice never replaces another one, so it shows that there is none any more.
    m_notices.Show(ImagesNotReceived{.camera = GetDescriptor(SECOND), .lostCount = 3}, "too many images");
    QCoreApplication::processEvents();
    EXPECT_THAT(GetNotice(), HasSubstr("이미지 3장을 받지 못했습니다."));
}

TEST_F(CCameraDeskViewModelTest, shouldSearchAgainWhenThatButtonIsPressed)
{
    m_network.SetFindResult(NetworkSurvey{});
    FindCameras();
    ASSERT_EQ(m_notice.GetButtonText().toStdString(), "다시 찾기");

    m_network.SetFindResult(CFakeCameraNetwork::GetSurvey());
    m_notice.InvokeAction();
    EXPECT_EQ(GetStatusText(), "카메라를 찾는 중");
    FinishJobs(m_searchThread);

    EXPECT_EQ(GetStatusText(), "카메라 9대를 찾음 · 연결한 카메라 없음");
    EXPECT_EQ(GetNotice(), "");
}

TEST_F(CCameraDeskViewModelTest, shouldHalveTheFrameRateOfTheCameraWhenThatButtonIsPressed)
{
    Connect(FIRST);
    Connect(SECOND);
    ASSERT_DOUBLE_EQ(m_network.GetCamera(FIRST).GetValue(CameraSetting::FrameRate).value, 12.0);
    Show(ImagesNotReceived{.camera = GetDescriptor(FIRST), .lostCount = 3});

    const steady_clock::time_point before = steady_clock::now();
    m_notice.InvokeAction();
    FinishJobs(m_cameraThread);
    ExpectCountedAnew(m_roster, m_network.GetCamera(FIRST), 0, before, steady_clock::now());

    EXPECT_DOUBLE_EQ(m_network.GetCamera(FIRST).GetValue(CameraSetting::FrameRate).value, 6.0);
    EXPECT_DOUBLE_EQ(m_network.GetCamera(SECOND).GetValue(CameraSetting::FrameRate).value, 12.0);
    EXPECT_FALSE(m_cameras.IsSearching());
}

TEST_F(CCameraDeskViewModelTest, shouldOnlyRemoveANoticeWhoseButtonPromisesNothingElse)
{
    Connect(FIRST);
    Show(CameraLost{.camera = GetDescriptor(FIRST)});

    m_notice.InvokeAction();
    FinishJobs(m_cameraThread);

    EXPECT_EQ(GetNotice(), "");
    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_DOUBLE_EQ(m_network.GetCamera(FIRST).GetValue(CameraSetting::FrameRate).value, 12.0);
}

// Unexpected errors

TEST_F(CCameraDeskViewModelTest, shouldTellAboutASearchThatFailedUnexpectedlyAndKeepTheList)
{
    m_network.SetOnFind([](const std::stop_token&) { throw std::runtime_error{"broken"}; });

    FindCameras();
    FinishJobs(m_cameraThread);

    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_EQ(GetStatusText(), "카메라 9대를 찾음 · 연결한 카메라 없음");
    EXPECT_TRUE(m_viewModel.CanFind());
    EXPECT_EQ(std::ranges::count(m_logger.GetLines(), "[error] unexpected_error cause=broken"), 1);
}

TEST_F(CCameraDeskViewModelTest, shouldTellAboutAnUnexpectedErrorOfTheLinkThreadAndGoOn)
{
    m_network.GetCamera(FIRST).SetOnOpen([](const std::stop_token&) { throw std::runtime_error{"broken"}; });

    m_viewModel.Check(QString::fromStdString(FIRST), true);
    RunUntil([this] { return m_notice.IsVisible(); });
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);

    FinishJobs(m_linkThread);
    Connect(SECOND);
}

TEST_F(CCameraDeskViewModelTest, shouldTellAboutAnUnexpectedErrorOfTheCameraThread)
{
    Connect(FIRST);
    m_network.GetCamera(FIRST).SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"broken"}; });
    Show(ImagesNotReceived{.camera = GetDescriptor(FIRST), .lostCount = 3});

    m_notice.InvokeAction();
    FinishJobs(m_cameraThread);

    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
}

TEST_F(CCameraDeskViewModelTest, shouldGoOnLookingAtTheCamerasAfterAnUnexpectedError)
{
    CBrokenOnceObserver observer;
    CCameraWatch watch{m_roster, m_notices, observer};
    CCameraDeskViewModel viewModel{
        m_cameraThread,
        m_linkThread,
        {.link = m_link, .roster = m_roster, .watch = watch, .tuning = m_tuning, .notices = m_notices},
        {.events = m_events, .cameras = m_cameras, .list = m_list, .cells = m_cells, .settings = m_settings, .notice = m_notice, .frames = m_frames},
        LOG_FILE,
    };

    viewModel.StartUp();
    RunUntil([&observer] { return observer.GetLookCount() > 2; });
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);

    // The jobs use the objects of this test, so they end before those are gone.
    m_cameraThread.Shutdown();
    m_linkThread.Shutdown();
}

// The regular work

TEST_F(CCameraDeskViewModelTest, shouldLookAtTheCamerasOnceAfterTheCameraThreadWasBusy)
{
    int iLooks = 0;
    QObject::connect(&m_events, &CCameraEvents::StatsChanged, [&iLooks] { ++iLooks; });
    Connect(FIRST);
    // A camera without images is lost a moment after the first look is posted, but before it begins.
    ASSERT_TRUE(m_roster.Lend(FIRST, steady_clock::now(), {}));
    m_roster.Return(FIRST, steady_clock::now() + 2 * CCameraDeskViewModel::WORK_INTERVAL - CCameraWatch::LOST_AFTER);
    CBusyThread busyCamera{m_cameraThread};

    m_viewModel.StartUp();
    RunForSomeIntervals();
    EXPECT_EQ(iLooks, 0);

    busyCamera.End();
    WaitForJobs(m_cameraThread);
    // Not the timer, which would ask for the next look.
    QCoreApplication::sendPostedEvents();
    EXPECT_EQ(iLooks, 1);
    EXPECT_EQ(GetStatus(FIRST), "lost");

    RunUntil([&iLooks] { return iLooks > 2; });
}

TEST_F(CCameraDeskViewModelTest, shouldFindOutOnItsOwnThatThereIsSomethingToConnect)
{
    CBusyThread busyLink{m_linkThread};
    m_viewModel.StartUp();
    RunForSomeIntervals();
    ASSERT_TRUE(m_roster.Check(FIRST));
    ASSERT_TRUE(m_roster.Check(SECOND));

    busyLink.End();
    WaitForJobs(m_linkThread);
    // One job was posted, and it connects one camera.
    EXPECT_TRUE(m_network.GetCamera(FIRST).IsConnected());
    EXPECT_FALSE(m_network.GetCamera(SECOND).IsConnected());

    RunUntil([this] { return m_network.GetCamera(SECOND).IsConnected(); });
}

TEST_F(CCameraDeskViewModelTest, shouldConnectALostCameraAgainThatIsDueWhenTheLinkThreadGetsToIt)
{
    Connect(FIRST);
    const steady_clock::time_point due = steady_clock::now() + 2 * CCameraDeskViewModel::WORK_INTERVAL;
    Lose(FIRST, due - CCameraRoster::RETRY_INTERVAL);
    // Nothing is due yet but the end of the dead connection, for which a check without effect is enough.
    m_viewModel.Check(QString::fromStdString(SECOND), false);
    RunUntil([this] { return std::ranges::contains(m_network.GetCamera(FIRST).GetCalls(), "Disconnect"); });
    CBusyThread busyLink{m_linkThread};

    m_viewModel.Check(QString::fromStdString(SECOND), false);
    FinishJobs(m_cameraThread);
    RunUntil([due] { return steady_clock::now() >= due; });
    busyLink.End();
    WaitForJobs(m_linkThread);

    EXPECT_TRUE(m_network.GetCamera(FIRST).IsConnected());
}

// The start and the end of the program

TEST_F(CCameraDeskViewModelTest, shouldLoadThePresetsAtTheStart)
{
    m_presetRepository.SetLoadResult(std::unexpected{"broken"});

    m_viewModel.StartUp();
    FinishJobs(m_cameraThread);

    EXPECT_EQ(GetNotice(), PRESETS_UNREADABLE);
}

TEST_F(CCameraDeskViewModelTest, shouldDisconnectEveryCameraAtTheEndAndStopTheRegularWork)
{
    int iLooks = 0;
    QObject::connect(&m_events, &CCameraEvents::StatsChanged, [&iLooks] { ++iLooks; });
    m_viewModel.StartUp();
    RunUntil([&iLooks] { return iLooks > 0; });
    Connect(FIRST);
    Connect(SECOND);
    CBusyThread busyLink{m_linkThread};

    m_viewModel.BeginShutdown();
    FinishJobs(m_cameraThread);
    iLooks = 0;
    RunForSomeIntervals();
    EXPECT_EQ(iLooks, 0);
    // Only the link thread may disconnect them.
    EXPECT_TRUE(m_network.GetCamera(FIRST).IsConnected());
    EXPECT_TRUE(m_network.GetCamera(SECOND).IsConnected());

    busyLink.End();
    m_linkThread.Shutdown();
    for (const std::string& sSerialNumber : {FIRST, SECOND})
    {
        EXPECT_FALSE(m_network.GetCamera(sSerialNumber).IsConnected());
        EXPECT_THAT(m_network.GetCamera(sSerialNumber).GetCalls(), Contains(StartsWith("RestoreShooting")));
    }
}

// QML

TEST_F(CCameraDeskViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property CameraDeskViewModel cameraDesk
        readonly property CameraListModel list: cameraDesk.list
        readonly property VideoCellModel cells: cameraDesk.cells
        readonly property CameraSettingsViewModel settings: cameraDesk.settings
        readonly property CameraNoticeViewModel notice: cameraDesk.notice
        readonly property FrameRouter frames: cameraDesk.frames
        readonly property string selected: cameraDesk.selectedSerial
        readonly property string connectedText: cameraDesk.connectedText
        readonly property bool canFind: cameraDesk.canFind
        readonly property string statusText: cameraDesk.statusText
        readonly property string ports: cameraDesk.portLoads.map(port => `${port.text} ${port.share} ${port.high} ${port.limited}`).join(", ")
        function check(serial: string, checked: bool) { cameraDesk.Check(serial, checked) }
        function select(serial: string) { cameraDesk.Select(serial) }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"cameraDesk", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto read = [&pObject](const char* pszName) { return pObject->property(pszName).toString().toStdString(); };
    const auto getShown = [&read] { return std::format("{} | {} | {} | {}", read("selected"), read("connectedText"), read("canFind"), read("statusText")); };
    EXPECT_EQ(pObject->property("list").value<CCameraListModel*>(), &m_list);
    EXPECT_EQ(pObject->property("cells").value<CVideoCellModel*>(), &m_cells);
    EXPECT_EQ(pObject->property("settings").value<CCameraSettingsViewModel*>(), &m_settings);
    EXPECT_EQ(pObject->property("notice").value<CCameraNoticeViewModel*>(), &m_notice);
    EXPECT_EQ(pObject->property("frames").value<CFrameRouter*>(), &m_frames);
    EXPECT_EQ(getShown(), " | 0대 | true | 카메라 9대를 찾음 · 연결한 카메라 없음");

    QMetaObject::invokeMethod(pObject.get(), "check", QString::fromStdString(FIRST), true);
    RunUntil([this] { return GetStatus(FIRST) == "connected"; });
    EXPECT_EQ(getShown(), "SERIAL1 | 1대 | true | 카메라 1대의 영상을 보는 중");

    QMetaObject::invokeMethod(pObject.get(), "select", QString::fromStdString(SECOND));
    EXPECT_EQ(read("selected"), SECOND);

    m_events.OnStats({}, {{.iPortNumber = 1, .megabitsPerSecond = 500.0, .limitMegabitsPerSecond = 1000.0}});
    QCoreApplication::processEvents();
    EXPECT_EQ(read("ports"), "포트 1 · 500 / 1000 Mbps 0.5 false true");

    m_cameras.Find();
    EXPECT_EQ(read("canFind"), "false");
    EXPECT_EQ(read("statusText"), "카메라를 찾는 중");
}

TEST(CameraDeskViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "CameraDeskViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
