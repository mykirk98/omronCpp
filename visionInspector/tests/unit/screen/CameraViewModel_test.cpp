#include "CameraViewModel.h"

#include <atomic>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QStringList>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraSearch.h"
#include "FakeCameraGateway.h"
#include "FakeLogger.h"
#include "FakeSettingsRepository.h"
#include "ISettingsRepository.h"
#include "JobThread.h"
#include "Notice.h"
#include "NoticeViewModel.h"
#include "ScreenTestTools.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "WaitUntil.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::StartsWith;

static const CameraDescriptor TABLE_2{.sSerialNumber = "SERIAL2", .sModelName = "MODEL-12", .sTableName = "2MP_1"};
static const CameraDescriptor TABLE_12{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
static const CameraDescriptor OTHER{.sSerialNumber = "SERIAL3", .sModelName = "MODEL-5", .sTableName = ""};
static const std::string NOT_FOUND = "카메라를 찾지 못했습니다.";
static const std::string UNEXPECTED_ERROR = "예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: /logs/2026-12-28-01.log";

/** @brief Write what the window shows of the cameras, with a star at the selected one. */
static std::string GetShown(const CCameraViewModel& viewModel)
{
    QStringList names = viewModel.GetNames();
    if (viewModel.GetSelectedIndex() >= 0)
    {
        names[viewModel.GetSelectedIndex()].append('*');
    }

    return (viewModel.IsSearching() ? "searching " : "") + (names.isEmpty() ? "nothing" : names.join(", ").toStdString());
}

/** @brief A disk that fails in a way that nobody expects. */
class CBrokenSettingsRepository final : public ISettingsRepository
{
public:
    [[nodiscard]] std::expected<std::optional<Settings>, std::string> Load() const override
    {
        return std::nullopt;
    }

    [[nodiscard]] std::expected<void, std::string> Save(const Settings&) override
    {
        throw std::runtime_error{"broken"};
    }
};

/** @brief A program in the dataset mode, on a network with three cameras. */
class CCameraViewModelTest : public testing::Test
{
protected:
    CCameraViewModelTest()
    {
        m_gateway.SetFindResult({{OTHER, TABLE_12, TABLE_2}});
        m_gateway.SetOnFind([this](const std::stop_token&) {
            ++m_iSearches;
            m_bHeld.wait(true);
        });
    }

    void TearDown() override
    {
        // The jobs use the view model, so they end first, as in the program.
        LetSearchesEnd();
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
    }

    /** @brief Keep every search from ending until `LetSearchesEnd` is called. */
    void HoldSearches()
    {
        m_bHeld = true;
    }

    void LetSearchesEnd()
    {
        m_bHeld = false;
        m_bHeld.notify_all();
    }

    /** @brief Wait until all searches have ended and the window shows what they found. */
    void FinishSearches()
    {
        LetSearchesEnd();
        WaitForJobs(m_searchThread);
        QCoreApplication::processEvents();
    }

    /** @brief Change to the live mode and wait until the search has ended. */
    void EnterLiveMode()
    {
        m_viewModel.SetLiveMode(true);
        FinishSearches();
    }

    /** @brief Tell which cameras were saved as the last one. */
    std::vector<std::optional<std::string>> GetSavedSerials()
    {
        WaitForJobs(m_jobThread);
        std::vector<std::optional<std::string>> serials;
        for (const Settings& settings : m_settingsRepository.GetSaves())
        {
            serials.push_back(settings.cameraSerial);
        }

        return serials;
    }

    std::string GetNotice() const
    {
        return m_notice.GetText().toStdString();
    }

    std::atomic<int> m_iSearches = 0;
    std::atomic<bool> m_bHeld = false;
    std::vector<std::string> m_calls;
    CFakeCameraGateway m_gateway{m_calls};
    CFakeLogger m_logger;
    CCameraSearch m_search{m_gateway, m_logger};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    CNoticeViewModel m_notice;
    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger};
    CCameraViewModel m_viewModel{m_jobThread, m_searchThread, {.pSearch = &m_search, .settings = m_settings}, m_notice, "/logs/2026-12-28-01.log"};
};

// The search

TEST_F(CCameraViewModelTest, shouldSearchAsSoonAsTheModeIsTheLiveOne)
{
    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetShown(m_viewModel), "nothing");

    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetShown(m_viewModel), "searching nothing");
    EXPECT_EQ(m_viewModel.GetSelected(), std::nullopt);

    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)");
    EXPECT_EQ(m_viewModel.GetSelected(), TABLE_2);
    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_EQ(m_iSearches, 1);
}

TEST_F(CCameraViewModelTest, shouldForgetTheCamerasWhenItSearchesAgain)
{
    EnterLiveMode();

    m_gateway.SetFindResult({{OTHER}});
    m_viewModel.Find();
    EXPECT_EQ(GetShown(m_viewModel), "searching nothing");
    EXPECT_EQ(m_viewModel.GetSelected(), std::nullopt);

    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "MODEL-5 (SERIAL3)*");
    EXPECT_EQ(m_iSearches, 2);
}

TEST_F(CCameraViewModelTest, shouldSearchOnceWhenNobodySearchedBefore)
{
    m_viewModel.FindOnce();
    EXPECT_EQ(GetShown(m_viewModel), "searching nothing");
    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)");

    m_viewModel.FindOnce();
    EXPECT_FALSE(m_viewModel.IsSearching());
    EXPECT_EQ(m_iSearches, 1);
}

TEST_F(CCameraViewModelTest, shouldNotSearchOnceMoreWhenAnotherSearchFoundNoCamera)
{
    m_gateway.SetFindResult({});
    EnterLiveMode();

    m_viewModel.FindOnce();

    EXPECT_FALSE(m_viewModel.IsSearching());
    EXPECT_EQ(m_iSearches, 1);
}

TEST_F(CCameraViewModelTest, shouldSearchWhileTheJobThreadIsBusy)
{
    std::atomic<bool> bBusy = true;
    m_jobThread.Post([&bBusy](std::stop_token) { bBusy.wait(true); }, [] {});

    EnterLiveMode();

    EXPECT_EQ(GetShown(m_viewModel), "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)");
    bBusy = false;
    bBusy.notify_all();
    WaitForJobs(m_jobThread);
}

TEST_F(CCameraViewModelTest, shouldEndTheSearchWhenTheProgramEnds)
{
    std::atomic<bool> bStopped = false;
    m_gateway.SetOnFind([this, &bStopped](const std::stop_token& stopToken) {
        ++m_iSearches;
        bStopped = WaitUntil([&stopToken] { return stopToken.stop_requested(); });
    });
    m_viewModel.SetLiveMode(true);
    ASSERT_TRUE(WaitUntil([this] { return m_iSearches > 0; }));

    m_searchThread.Shutdown();
    QCoreApplication::processEvents();

    EXPECT_TRUE(bStopped);
    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

// What a person is told

TEST_F(CCameraViewModelTest, shouldTellThatThereIsNoCamera)
{
    m_gateway.SetFindResult({});

    EnterLiveMode();

    EXPECT_EQ(GetShown(m_viewModel), "nothing");
    EXPECT_EQ(m_viewModel.GetSelected(), std::nullopt);
    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));
}

TEST_F(CCameraViewModelTest, shouldTakeThatNoticeAwayOnlyWhenThereIsACamera)
{
    m_gateway.SetFindResult({});
    EnterLiveMode();

    m_viewModel.Find();
    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));
    FinishSearches();
    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));

    m_gateway.SetFindResult({{TABLE_2}});
    m_viewModel.Find();
    FinishSearches();
    EXPECT_EQ(GetNotice(), "");

    m_notice.Show(LightNotResponding{});
    m_viewModel.Find();
    FinishSearches();
    EXPECT_EQ(GetNotice(), "조명이 응답하지 않아 검사를 멈췄습니다.");
}

TEST_F(CCameraViewModelTest, shouldNotTellInTheDatasetModeThatThereIsNoCamera)
{
    m_gateway.SetFindResult({});
    HoldSearches();

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    EXPECT_TRUE(m_viewModel.IsSearching());
    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "nothing");
    EXPECT_FALSE(m_notice.IsVisible());

    // That search is over, so the next change of the mode begins another one.
    EnterLiveMode();
    EXPECT_EQ(m_iSearches, 2);
    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));
}

TEST_F(CCameraViewModelTest, shouldWaitForTheRunningSearchWhenTheModeIsTheLiveOneAgain)
{
    m_gateway.SetFindResult({});
    HoldSearches();

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    m_viewModel.SetLiveMode(true);
    FinishSearches();

    EXPECT_EQ(m_iSearches, 1);
    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));
}

TEST_F(CCameraViewModelTest, shouldNotTellAboutASearchThatEndsDuringAnInspection)
{
    EnterLiveMode();
    m_gateway.SetFindResult({});
    HoldSearches();
    m_viewModel.Find();

    m_viewModel.SetInspecting(true);
    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "nothing");
    EXPECT_FALSE(m_notice.IsVisible());

    m_gateway.SetOnFind([](const std::stop_token&) { throw std::runtime_error{"broken"}; });
    m_viewModel.Find();
    FinishSearches();
    EXPECT_FALSE(m_viewModel.IsSearching());
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CCameraViewModelTest, shouldTellAboutASearchThatEndsAfterTheInspection)
{
    EnterLiveMode();
    m_viewModel.SetInspecting(true);
    m_gateway.SetFindResult({});
    HoldSearches();
    m_viewModel.Find();

    m_viewModel.SetInspecting(false);
    FinishSearches();

    EXPECT_THAT(GetNotice(), StartsWith(NOT_FOUND));
}

// The selected camera

TEST_F(CCameraViewModelTest, shouldSelectTheCameraThatWasUsedLast)
{
    m_viewModel.SetLastSerial(TABLE_12.sSerialNumber);

    EnterLiveMode();

    EXPECT_EQ(GetShown(m_viewModel), "2MP_1, 12MP_2*, MODEL-5 (SERIAL3)");
    EXPECT_EQ(m_viewModel.GetSelected(), TABLE_12);
}

TEST_F(CCameraViewModelTest, shouldSelectTheFirstCameraWhenTheLastOneIsNotFound)
{
    m_viewModel.SetLastSerial("SERIAL9");

    EnterLiveMode();

    EXPECT_EQ(GetShown(m_viewModel), "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)");
}

// A person can change to the live mode before the start of the program has ended, which tells the last camera.

TEST_F(CCameraViewModelTest, shouldSelectTheLastCameraThatIsToldDuringTheSearch)
{
    HoldSearches();
    m_viewModel.SetLiveMode(true);

    m_viewModel.SetLastSerial(TABLE_12.sSerialNumber);
    FinishSearches();

    EXPECT_EQ(GetShown(m_viewModel), "2MP_1, 12MP_2*, MODEL-5 (SERIAL3)");
}

TEST_F(CCameraViewModelTest, shouldSelectTheLastCameraThatIsToldAfterTheSearch)
{
    EnterLiveMode();

    m_viewModel.SetLastSerial(TABLE_12.sSerialNumber);
    EXPECT_EQ(GetShown(m_viewModel), "2MP_1, 12MP_2*, MODEL-5 (SERIAL3)");
}

TEST_F(CCameraViewModelTest, shouldKeepTheCameraThatAPersonSelectedBeforeTheLastOneIsTold)
{
    EnterLiveMode();
    m_viewModel.Select(2);

    m_viewModel.SetLastSerial(TABLE_12.sSerialNumber);
    EXPECT_EQ(m_viewModel.GetSelected(), OTHER);
}

TEST_F(CCameraViewModelTest, shouldSaveOnlyTheCameraThatAPersonSelects)
{
    EnterLiveMode();
    m_viewModel.Find();
    FinishSearches();
    EXPECT_THAT(GetSavedSerials(), IsEmpty());

    m_viewModel.Select(1);
    EXPECT_EQ(GetShown(m_viewModel), "2MP_1, 12MP_2*, MODEL-5 (SERIAL3)");
    EXPECT_THAT(GetSavedSerials(), ElementsAre("SERIAL1"));

    // The next search selects it too, although it is not the first one.
    m_viewModel.Find();
    FinishSearches();
    EXPECT_EQ(m_viewModel.GetSelected(), TABLE_12);
    EXPECT_THAT(GetSavedSerials(), ElementsAre("SERIAL1"));
}

TEST_F(CCameraViewModelTest, shouldSaveTheCameraThatWasSelectedAlreadyWhenAPersonSelectsIt)
{
    EnterLiveMode();

    m_viewModel.Select(0);

    EXPECT_THAT(GetSavedSerials(), ElementsAre("SERIAL2"));
}

// Unexpected errors

TEST_F(CCameraViewModelTest, shouldTellAboutAnUnexpectedErrorAndSearchAgain)
{
    m_gateway.SetOnFind([](const std::stop_token&) { throw std::runtime_error{"broken"}; });
    m_viewModel.SetLiveMode(true);
    FinishSearches();
    EXPECT_EQ(GetShown(m_viewModel), "nothing");
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[error] unexpected_error cause=broken"));

    m_gateway.SetOnFind({});
    m_viewModel.Find();
    FinishSearches();
    EXPECT_EQ(m_viewModel.GetSelected(), TABLE_2);
}

TEST_F(CCameraViewModelTest, shouldNotTellInTheDatasetModeThatTheSearchFailed)
{
    HoldSearches();
    m_gateway.SetOnFind([this](const std::stop_token&) {
        m_bHeld.wait(true);
        throw std::runtime_error{"broken"};
    });

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    FinishSearches();

    EXPECT_FALSE(m_viewModel.IsSearching());
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CCameraViewModelTest, shouldTellTheCameraWorkspaceAboutAFailedSearchAlsoWhenTheInspectionDoesNotWaitForIt)
{
    std::vector<std::string> failures;
    QObject::connect(&m_viewModel, &CCameraViewModel::SearchFailed, [this, &failures] { failures.push_back(GetShown(m_viewModel)); });

    m_gateway.SetFindResult({});
    m_viewModel.FindOnce();
    FinishSearches();
    EXPECT_THAT(failures, IsEmpty());

    m_gateway.SetOnFind([](const std::stop_token&) { throw std::runtime_error{"broken"}; });
    m_viewModel.Find();
    FinishSearches();
    EXPECT_THAT(failures, ElementsAre("nothing"));
    EXPECT_FALSE(m_notice.IsVisible());

    m_viewModel.SetInspecting(true);
    EnterLiveMode();
    EXPECT_THAT(failures, ElementsAre("nothing", "nothing"));
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CCameraViewModelTest, shouldTellThatACameraCouldNotBeSavedUnexpectedly)
{
    CBrokenSettingsRepository repository;
    CSettingsKeeper settings{repository, m_logger};
    CCameraViewModel viewModel{m_jobThread, m_searchThread, {.pSearch = &m_search, .settings = settings}, m_notice, "/logs/2026-12-28-01.log"};
    viewModel.SetLiveMode(true);
    FinishSearches();

    viewModel.Select(1);
    WaitForJobs(m_jobThread);
    QCoreApplication::processEvents();

    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_EQ(viewModel.GetSelected(), TABLE_12);
}

// QML

TEST_F(CCameraViewModelTest, shouldTellEveryChange)
{
    std::vector<std::string> changes;
    QObject::connect(&m_viewModel, &CCameraViewModel::Changed, [this, &changes] { changes.push_back(GetShown(m_viewModel)); });

    EnterLiveMode();
    m_viewModel.SetLastSerial("SERIAL1");
    m_viewModel.Select(0);
    m_viewModel.SetLiveMode(false);

    EXPECT_THAT(changes, ElementsAre("searching nothing", "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)", "2MP_1, 12MP_2*, MODEL-5 (SERIAL3)", "2MP_1*, 12MP_2, MODEL-5 (SERIAL3)"));
}

TEST_F(CCameraViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property CameraViewModel cameras
        readonly property bool searching: cameras.searching
        readonly property string names: cameras.names.join(", ")
        readonly property int selectedIndex: cameras.selectedIndex
        function find() { cameras.Find() }
        function select(index: int) { cameras.Select(index) }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"cameras", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto getShown = [&pObject] {
        return std::format("{} | {} | {}", pObject->property("searching").toBool(), pObject->property("names").toString().toStdString(), pObject->property("selectedIndex").toInt());
    };
    EXPECT_EQ(getShown(), "false |  | -1");

    QMetaObject::invokeMethod(pObject.get(), "find");
    EXPECT_EQ(getShown(), "true |  | -1");
    FinishSearches();
    EXPECT_EQ(getShown(), "false | 2MP_1, 12MP_2, MODEL-5 (SERIAL3) | 0");

    QMetaObject::invokeMethod(pObject.get(), "select", 2);
    EXPECT_EQ(getShown(), "false | 2MP_1, 12MP_2, MODEL-5 (SERIAL3) | 2");
}

TEST(CameraViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "CameraViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
