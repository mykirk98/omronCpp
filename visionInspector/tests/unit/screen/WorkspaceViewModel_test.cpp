#include "WorkspaceViewModel.h"

#include <atomic>
#include <format>
#include <memory>
#include <stop_token>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraSearch.h"
#include "CameraViewModel.h"
#include "FakeCameraGateway.h"
#include "FakeLogger.h"
#include "FakeSettingsRepository.h"
#include "JobThread.h"
#include "NoticeViewModel.h"
#include "ScreenTestTools.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "Workspace.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;

/** @brief The program before its start has ended, in which nobody has searched for cameras yet. */
class CWorkspaceViewModelTest : public testing::Test
{
protected:
    CWorkspaceViewModelTest()
    {
        m_gateway.SetOnFind([this](const std::stop_token&) { ++m_iSearches; });
    }

    void TearDown() override
    {
        // The jobs use the other members, so they end first, as in the program.
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
    }

    /** @brief Count the searches for cameras so far, after the last one has ended. */
    int CountSearches()
    {
        WaitForJobs(m_searchThread);
        QCoreApplication::processEvents();
        return m_iSearches;
    }

    /** @brief Tell which workspaces were saved, after all jobs have ended. */
    std::vector<Workspace> GetSavedWorkspaces()
    {
        WaitForJobs(m_jobThread);
        std::vector<Workspace> workspaces;
        for (const Settings& settings : m_settingsRepository.GetSaves())
        {
            workspaces.push_back(settings.workspace);
        }

        return workspaces;
    }

    std::atomic<int> m_iSearches = 0;
    std::vector<std::string> m_calls;
    CFakeCameraGateway m_gateway{m_calls};
    CFakeLogger m_logger;
    CCameraSearch m_search{m_gateway, m_logger};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    CNoticeViewModel m_notice;
    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger};
    CCameraViewModel m_cameras{m_jobThread, m_searchThread, {.pSearch = &m_search, .settings = m_settings}, m_notice, "/logs/2026-12-28-01.log"};
    CWorkspaceViewModel m_viewModel{m_jobThread, m_settings, m_cameras, true};
};

// A person changes the workspace

TEST_F(CWorkspaceViewModelTest, shouldShowTheWorkspaceThatAPersonChoosesAndSaveIt)
{
    EXPECT_FALSE(m_viewModel.IsCamera());
    EXPECT_TRUE(m_viewModel.IsCameraAvailable());

    m_viewModel.Show(true);
    m_viewModel.Show(true);
    EXPECT_TRUE(m_viewModel.IsCamera());
    EXPECT_THAT(GetSavedWorkspaces(), ElementsAre(Workspace::Camera));

    m_viewModel.Show(false);
    EXPECT_FALSE(m_viewModel.IsCamera());
    EXPECT_THAT(GetSavedWorkspaces(), ElementsAre(Workspace::Camera, Workspace::Inspect));
}

TEST_F(CWorkspaceViewModelTest, shouldSaveTheWorkspaceWhenTheRunningInspectionHasEnded)
{
    std::atomic<bool> bInspecting = true;
    m_jobThread.Post([&bInspecting](std::stop_token) { bInspecting.wait(true); }, [] {});

    m_viewModel.Show(true);

    EXPECT_TRUE(m_viewModel.IsCamera());
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
    bInspecting = false;
    bInspecting.notify_all();
    EXPECT_THAT(GetSavedWorkspaces(), ElementsAre(Workspace::Camera));
}

TEST_F(CWorkspaceViewModelTest, shouldSearchForCamerasOnlyWhenTheirWorkspaceOpensForTheFirstTime)
{
    m_viewModel.Show(false);
    EXPECT_EQ(CountSearches(), 0);

    m_viewModel.Show(true);
    EXPECT_EQ(CountSearches(), 1);

    m_viewModel.Show(false);
    m_viewModel.Show(true);
    EXPECT_EQ(CountSearches(), 1);
}

TEST_F(CWorkspaceViewModelTest, shouldStayInTheInspectionWithoutTheCameraSdk)
{
    CWorkspaceViewModel viewModel{m_jobThread, m_settings, m_cameras, false};
    EXPECT_FALSE(viewModel.IsCameraAvailable());

    viewModel.ShowAtStart(Workspace::Camera);
    EXPECT_FALSE(viewModel.IsCamera());

    viewModel.Show(true);
    viewModel.Show(false);
    EXPECT_FALSE(viewModel.IsCamera());
    EXPECT_THAT(GetSavedWorkspaces(), IsEmpty());
    EXPECT_EQ(CountSearches(), 0);
}

// The start of the program

TEST_F(CWorkspaceViewModelTest, shouldStartInTheCameraWorkspaceWithASearch)
{
    m_viewModel.ShowAtStart(Workspace::Camera);

    EXPECT_TRUE(m_viewModel.IsCamera());
    EXPECT_EQ(CountSearches(), 1);
    // It was saved the last time.
    EXPECT_THAT(GetSavedWorkspaces(), IsEmpty());
}

TEST_F(CWorkspaceViewModelTest, shouldStartInTheInspectionWithoutASearch)
{
    m_viewModel.ShowAtStart(Workspace::Inspect);

    EXPECT_FALSE(m_viewModel.IsCamera());
    EXPECT_EQ(CountSearches(), 0);
}

TEST_F(CWorkspaceViewModelTest, shouldKeepTheWorkspaceThatWasChosenBeforeTheStartEnded)
{
    // The window shows this one until it knows better, but a person can ask for it all the same.
    m_viewModel.Show(false);

    m_viewModel.ShowAtStart(Workspace::Camera);

    EXPECT_FALSE(m_viewModel.IsCamera());
    EXPECT_EQ(CountSearches(), 0);
}

// QML

TEST_F(CWorkspaceViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property WorkspaceViewModel workspace
        readonly property bool camera: workspace.camera
        readonly property bool cameraAvailable: workspace.cameraAvailable
        function show(camera: bool) { workspace.Show(camera) }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"workspace", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto getShown = [&pObject] { return std::format("{} {}", pObject->property("camera").toBool(), pObject->property("cameraAvailable").toBool()); };
    EXPECT_EQ(getShown(), "false true");

    QMetaObject::invokeMethod(pObject.get(), "show", true);

    EXPECT_EQ(getShown(), "true true");
}

TEST(WorkspaceViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "WorkspaceViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
