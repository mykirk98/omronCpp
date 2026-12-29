#include "InspectorViewModel.h"

#include <atomic>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

#include <QCoreApplication>
#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QVariant>
#include <Qt>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraSearch.h"
#include "CameraViewModel.h"
#include "CurrentBasis.h"
#include "DatasetInspection.h"
#include "FakeCameraGateway.h"
#include "FakeCaptureStore.h"
#include "FakeClock.h"
#include "FakeImageFolder.h"
#include "FakeImageReader.h"
#include "FakeLight.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "FakeResultWriter.h"
#include "FakeSettingsRepository.h"
#include "FolderSelection.h"
#include "IResultWriter.h"
#include "InspectionItem.h"
#include "InspectionListModel.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "JobThread.h"
#include "LiveCapture.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Notice.h"
#include "NoticeViewModel.h"
#include "NutImage.h"
#include "ReferenceCreation.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"
#include "ReferenceViewModel.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "SampleItems.h"
#include "SampleReference.h"
#include "ScreenTestTools.h"
#include "SelectionViewModel.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "Startup.h"
#include "StorageFailure.h"
#include "Workspace.h"
#include "WorkspaceViewModel.h"

using testing::Each;
using testing::ElementsAre;
using testing::Field;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::SizeIs;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 1, .iDay = 2, .iHour = 3, .iMinute = 4, .iSecond = 59, .iUtcOffsetMinutes = 540};
static const std::filesystem::path FOLDER = "/images/nuts";
static const std::filesystem::path LOG_FILE = "/logs/2026-12-28-01.log";
static const std::string UNEXPECTED_ERROR = "예상하지 못한 오류로 하던 일을 멈췄습니다. 자세한 내용은 로그 파일에 있습니다: /logs/2026-12-28-01.log";
static const std::string NO_IMAGES = "고른 폴더에 이미지가 없습니다. png, jpg, bmp, tif 파일이 든 폴더를 골라 주세요.";
static const std::string STOPPED = "멈췄습니다. 「시작」을 누르면 이어서 검사합니다.";

// So small that judging takes no time, and of another size than the reference.
static const cv::Size IMAGE_SIZE{4, 3};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult NG = CInspectionResult::Ng(IMAGE_SIZE, {{.outline = {{0.0F, 0.0F}, {2.0F, 0.0F}, {0.0F, 2.0F}}, .iArea = 2}});
static const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
static const CInspectionResult SIZE_DIFFERS = CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

/** @brief Name the buttons that can be pressed. */
static std::string GetButtons(const CInspectorViewModel& viewModel)
{
    std::string sButtons;
    const auto add = [&sButtons](bool bAllowed, std::string_view name) {
        if (bAllowed)
        {
            sButtons.append(sButtons.empty() ? "" : " ").append(name);
        }
    };
    add(viewModel.CanChangeMode(), "mode");
    add(viewModel.CanEnterLive(), "live");
    add(viewModel.CanSelectFolder(), "folder");
    add(viewModel.CanSelectCamera(), "camera");
    add(viewModel.CanStart(), "start");
    add(viewModel.CanStop(), "stop");
    add(viewModel.CanChangeSettings(), "settings");
    add(viewModel.CanReinspect(), "reinspect");
    add(viewModel.CanSaveResults(), "save");
    return sButtons;
}

/** @brief Write what the window shows of the two rates and the reason why there is none. */
static std::string GetRates(const CInspectorViewModel& viewModel)
{
    return std::format("{} | {} | {}", viewModel.GetCaughtRateText().toStdString(), viewModel.GetFalseAlarmRateText().toStdString(), viewModel.GetRatesNoteText().toStdString());
}

/** @brief Make lines that all have the same result. */
static std::vector<InspectionItem> MakeItems(size_t count, std::optional<Truth> truth, const std::optional<CInspectionResult>& result)
{
    return {count, MakeItem("a.png", truth, result)};
}

/** @brief Join lists of lines to one list. */
static std::vector<InspectionItem> Join(const std::vector<std::vector<InspectionItem>>& parts)
{
    std::vector<InspectionItem> items;
    for (const std::vector<InspectionItem>& part : parts)
    {
        items.insert(items.end(), part.begin(), part.end());
    }

    return items;
}

/**
 * @brief A place in a job where the job waits until the test lets it go on.
 */
class CGate final
{
public:
    /** @brief Wait for `Open`, on the job thread and only once. */
    void Pass()
    {
        m_reached.count_down();
        m_opened.wait();
    }

    /** @brief Wait until the job is at the gate. */
    void WaitForJob()
    {
        m_reached.wait();
    }

    /** @brief Let the job go on. */
    void Open()
    {
        m_opened.count_down();
    }

private:
    std::latch m_reached{1};
    std::latch m_opened{1};
};

/**
 * @brief The whole program without its window, its files and its first start.
 */
class CInspectorViewModelTest : public testing::Test
{
protected:
    /** @param bCameraSdk Whether the program was built with the camera SDK. */
    explicit CInspectorViewModelTest(bool bCameraSdk = false)
        : m_bCameraSdk{bCameraSdk}
    {
    }

    void TearDown() override
    {
        // The jobs use the view model, so they end first, as in the program.
        m_jobThread.Shutdown();
        m_searchThread.Shutdown();
    }

    /** @brief Fill a folder with images that can be read. */
    void AddImages(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& names)
    {
        m_lister.SetFiles(folder, names);
        for (const std::filesystem::path& name : names)
        {
            m_reader.SetImage(folder / name, cv::Mat::zeros(IMAGE_SIZE, CV_8UC3));
        }
    }

    /** @brief Fill a folder with images of normal nuts, which are enough for a reference from 20 on. */
    void AddNuts(const std::filesystem::path& folder, int iCount)
    {
        std::vector<std::filesystem::path> names;
        for (int iNumber = 1; iNumber <= iCount; ++iNumber)
        {
            names.emplace_back(std::format("{}.png", iNumber));
            m_reader.SetImage(folder / names.back(), DrawNutImage({.scale = 0.9}));
        }

        m_lister.SetFiles(folder, names);
    }

    /** @brief Wait until all jobs have ended and the window shows what they reported, but do not wait for a search for cameras. */
    void FinishJobsDuringSearch()
    {
        WaitForJobs(m_jobThread);
        QCoreApplication::processEvents();
    }

    /** @brief Wait until all jobs and the search for cameras have ended and the window shows what they reported. */
    void FinishJobs()
    {
        // The start of the program can begin a search.
        FinishJobsDuringSearch();
        WaitForJobs(m_searchThread);
        QCoreApplication::processEvents();
    }

    /** @brief Start the program with images in `FOLDER`, which was used the last time, and with a reference if asked for. */
    void StartUpWithImages(const std::vector<std::filesystem::path>& names, bool bReference = false)
    {
        AddImages(FOLDER, names);
        m_settingsRepository.SetLoadResult(Settings{.mode = Mode::Dataset, .datasetFolder = FOLDER, .cameraSerial = std::nullopt, .sensitivity = CSensitivity::FromLevel(7).value()});
        if (bReference)
        {
            m_referenceRepository.SetLoadResult(Mode::Dataset, MakeSampleReference("너트"));
        }

        StartUp();
    }

    /** @brief Start the program and wait until it did. */
    void StartUp()
    {
        m_viewModel.StartUp();
        FinishJobs();
    }

    /** @brief Inspect the list until the end. */
    void InspectAll()
    {
        m_viewModel.Start();
        FinishJobs();
        EXPECT_FALSE(m_viewModel.IsInspecting());
    }

    /** @brief Inspect the list and stop at an image, which still gets its verdict. */
    void InspectAndStopAt(const std::filesystem::path& image)
    {
        CGate gate;
        HoldAt(image, gate);
        m_viewModel.Start();
        gate.WaitForJob();
        m_viewModel.Stop();
        gate.Open();
        FinishJobs();
        m_reader.SetOnRead({});
    }

    /** @brief Show a list that no job made. */
    void ShowList(const std::vector<InspectionItem>& items)
    {
        m_list.OnListReplaced(items, Summarize(items));
        QCoreApplication::processEvents();
    }

    /** @brief Hold the inspection while it reads an image. */
    void HoldAt(const std::filesystem::path& image, CGate& gate)
    {
        m_reader.SetOnRead([image, &gate](const std::filesystem::path& file) {
            if (file == FOLDER / image)
            {
                gate.Pass();
            }
        });
    }

    /** @brief Read the results of the list of the dataset mode. */
    std::vector<std::optional<CInspectionResult>> GetResults() const
    {
        return ::GetResults(m_list.GetItems());
    }

    std::string GetStatus() const
    {
        return m_viewModel.GetStatusText().toStdString();
    }

    std::string GetSummary() const
    {
        return m_viewModel.GetSummaryText().toStdString();
    }

    std::string GetProgress() const
    {
        return m_viewModel.GetProgressText().toStdString();
    }

    std::string GetNotice() const
    {
        return m_notice.GetText().toStdString();
    }

    const bool m_bCameraSdk;
    CFakeImageFolder m_lister;
    CFakeImageReader m_reader;
    CFakeSettingsRepository m_settingsRepository;
    CFakeReferenceRepository m_referenceRepository;
    CFakeResultWriter m_writer;
    CFakeLogger m_logger;
    const CFakeClock m_clock{NOW};

    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    CReferenceShelf m_references{m_referenceRepository, m_logger};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    const CCurrentBasis m_liveBasis{Mode::Live, m_references, m_settings};
    CInspectionListModel m_list;
    CInspectionListModel m_liveList;
    CInspectionSession m_session{m_list};
    CInspectionSession m_liveSession{m_liveList};
    CStartup m_startup{m_settings, m_references, m_session, StartupPorts{.lister = m_lister, .logger = m_logger}, m_bCameraSdk};
    CFolderSelection m_folderSelection{m_lister, m_session, m_settings, m_logger};
    CDatasetInspection m_inspection{m_session, m_basis, m_reader, m_logger};
    CReinspection m_reinspection{m_session, m_basis, m_reader, m_logger};
    CReinspection m_liveReinspection{m_liveSession, m_liveBasis, m_reader, m_logger};
    CResultExport m_export{m_session, m_writer, m_clock, m_logger};
    CResultExport m_liveExport{m_liveSession, m_writer, m_clock, m_logger};
    CReferenceCreation m_creation{m_lister, m_reader, m_references, m_clock, m_logger};
    std::vector<std::string> m_cameraCalls; ///< What the camera, the light and the disk were asked for
    CFakeCameraGateway m_cameraGateway{m_cameraCalls};
    CCameraSearch m_cameraSearch{m_cameraGateway, m_logger};
    CFakeLight m_light{m_cameraCalls};
    CFakeCaptureStore m_captureStore{m_cameraCalls};
    CLiveCapture m_liveCapture{m_liveSession, m_liveBasis, {.camera = m_cameraGateway, .light = m_light, .store = m_captureStore, .clock = m_clock, .logger = m_logger}};
    const InspectorUseCases m_useCases{.startup = m_startup, .folderSelection = m_folderSelection, .datasetInspection = m_inspection, .pLiveCapture = m_bCameraSdk ? &m_liveCapture : nullptr, .datasetReinspection = m_reinspection, .liveReinspection = m_liveReinspection, .datasetExport = m_export, .liveExport = m_liveExport, .settings = m_settings};

    CJobThread m_jobThread{m_logger};
    CJobThread m_searchThread{m_logger};
    CSelectionViewModel m_selection{m_list};
    CNoticeViewModel m_notice;
    CCameraViewModel m_cameras{m_jobThread, m_searchThread, {.pSearch = m_bCameraSdk ? &m_cameraSearch : nullptr, .settings = m_settings}, m_notice, LOG_FILE};
    CReferenceViewModel m_reference{m_jobThread, m_creation, LOG_FILE};
    CWorkspaceViewModel m_workspace{m_jobThread, m_settings, m_cameras, m_bCameraSdk};
    const InspectorParts m_parts{.datasetList = m_list, .liveList = m_liveList, .selection = m_selection, .notice = m_notice, .cameras = m_cameras, .reference = m_reference, .workspace = m_workspace};
    CInspectorViewModel m_viewModel{m_jobThread, m_useCases, m_parts, m_bCameraSdk, LOG_FILE};
};

// The start of the program

TEST_F(CInspectorViewModelTest, shouldAskForAnImageFolderAtTheVeryFirstStart)
{
    StartUp();

    EXPECT_FALSE(m_viewModel.IsLiveMode());
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder settings");
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "");
    EXPECT_EQ(m_viewModel.GetSensitivity(), 5);
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 0장 · 검사함 0장");
    EXPECT_EQ(GetRates(m_viewModel), " |  | ");
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
    EXPECT_EQ(GetProgress(), "");
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldGoOnWhereAPersonLeftTheProgram)
{
    m_referenceRepository.SetLoadResult(Mode::Live, MakeSampleReference("너트 (카메라)"));
    StartUpWithImages({"good/1.png", "good/2.png"}, true);

    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
    EXPECT_EQ(m_viewModel.GetSensitivity(), 7);
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 2장 · 검사함 0장");
    EXPECT_EQ(GetProgress(), "0 / 2");
    EXPECT_EQ(GetStatus(), "");
    EXPECT_EQ(m_reference.GetName().toStdString(), "너트");
    EXPECT_TRUE(m_reference.Has(Mode::Live));
    EXPECT_FALSE(m_notice.IsVisible());
    // Nothing is inspected before somebody asks for it.
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings");
}

TEST_F(CInspectorViewModelTest, shouldAskForAnotherFolderWhenTheLastOneIsEmpty)
{
    StartUpWithImages({});

    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder settings");
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
}

TEST_F(CInspectorViewModelTest, shouldShowTheLastOfTheProblemsAtTheStart)
{
    m_settingsRepository.SetLoadResult(Settings{.mode = Mode::Dataset, .datasetFolder = "/missing", .cameraSerial = std::nullopt, .sensitivity = {}});
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});

    StartUp();

    EXPECT_EQ(GetNotice(), "데이터셋 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요.");
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "");
    // Who logs the problems logs them once.
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(HasSubstr("last_folder_missing"), HasSubstr("reference_unreadable")));
}

TEST_F(CInspectorViewModelTest, shouldKeepTheSensitivityThatWasChosenBeforeTheStartEnded)
{
    AddImages(FOLDER, {"1.png"});
    m_settingsRepository.SetLoadResult(Settings{.mode = Mode::Dataset, .datasetFolder = FOLDER, .cameraSerial = std::nullopt, .sensitivity = CSensitivity::FromLevel(7).value()});

    m_viewModel.StartUp();
    m_viewModel.SetSensitivity(3);
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetSensitivity(), 3);
    ASSERT_THAT(m_settingsRepository.GetSaves(), SizeIs(1));
    EXPECT_EQ(m_settingsRepository.GetSaves()[0].sensitivity.GetLevel(), 3);
    EXPECT_EQ(m_settingsRepository.GetSaves()[0].datasetFolder, FOLDER);
}

TEST_F(CInspectorViewModelTest, shouldStayInTheDatasetModeWithoutTheCameraSdk)
{
    m_settingsRepository.SetLoadResult(Settings{.mode = Mode::Live, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = {}});
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"broken"});

    StartUp();
    m_viewModel.SetLiveMode(true);
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsCameraSdkAvailable());
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder settings");
    EXPECT_FALSE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
    // The reference that cannot be read is only for the live mode.
    EXPECT_FALSE(m_notice.IsVisible());
    ASSERT_THAT(m_settingsRepository.GetSaves(), SizeIs(1));
    EXPECT_EQ(m_settingsRepository.GetSaves()[0].mode, Mode::Dataset);
}

// The image folder

TEST_F(CInspectorViewModelTest, shouldShowTheImagesOfTheSelectedFolder)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    const std::filesystem::path folder = "/images/금속 너트 #1 (50%25)?";
    AddImages(folder, {"good/1.png", "good/2.png", "bent/1.png"});

    m_viewModel.SelectFolder(GetUrl(folder));
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), folder.string());
    EXPECT_EQ(m_settingsRepository.GetSaves().back().datasetFolder, folder);
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 3장 · 검사함 0장");
    EXPECT_EQ(GetStatus(), "이미지 3장을 찾았습니다.");
    EXPECT_EQ(GetProgress(), "0 / 3");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldKeepTheListWhenTheSelectedFolderHasNoImages)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    m_lister.SetFiles("/images/empty", {"notes.txt"});

    m_viewModel.SelectFolder(GetUrl("/images/empty"));
    FinishJobs();

    EXPECT_EQ(GetNotice(), NO_IMAGES);
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE));
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
}

TEST_F(CInspectorViewModelTest, shouldTakeTheNoticeAboutTheOldListAwayWithThatList)
{
    StartUpWithImages({"1.png", "2.png"});
    m_reader.RemoveImage(FOLDER / "2.png");
    InspectAll();
    const std::string sUnreadable = "이미지 1장을 읽지 못해 건너뛰었습니다. 나머지 1장은 검사했습니다.";
    EXPECT_EQ(GetNotice(), sUnreadable);
    AddImages("/images/other", {"3.png"});

    m_viewModel.SelectFolder(GetUrl("/images/other"));
    // The old list is still there, and so is what the notice is about.
    EXPECT_EQ(GetNotice(), sUnreadable);
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 1장 · 검사함 0장");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldNotUseTheListWhileAnotherOneIsOnItsWay)
{
    StartUpWithImages({"1.png"}, true);
    InspectAll();
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings reinspect save");
    CGate gate;
    m_lister.SetOnList([this, &gate] {
        if (m_lister.GetListedFolders().back() == "/images/second")
        {
            gate.Pass();
        }
    });

    m_viewModel.SelectFolder(GetUrl("/images/first"));
    m_viewModel.SelectFolder(GetUrl("/images/second"));
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder settings");
    gate.WaitForJob();
    // The first folder is done, but the second one is not.
    QCoreApplication::processEvents();
    EXPECT_EQ(GetNotice(), NO_IMAGES);
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder settings");
    m_viewModel.Start();
    m_viewModel.Reinspect();
    m_viewModel.SaveResults();
    EXPECT_FALSE(m_viewModel.IsInspecting());
    gate.Open();
    FinishJobs();

    // Neither folder has images, so the old list is still there to be used.
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings reinspect save");
    EXPECT_THAT(m_writer.GetWrites(), IsEmpty());
    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(1));
}

TEST_F(CInspectorViewModelTest, shouldSaveTheResultsThatWereOnTheScreenBeforeAnotherFolder)
{
    StartUpWithImages({"1.png", "2.png"});
    InspectAll();
    AddImages("/images/other", {"3.png"});

    m_viewModel.SaveResults();
    m_viewModel.SelectFolder(GetUrl("/images/other"));
    FinishJobs();

    ASSERT_THAT(m_writer.GetWrites(), SizeIs(1));
    EXPECT_THAT(m_writer.GetWrites()[0].rows, SizeIs(2));
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 1장 · 검사함 0장");
}

// The inspection

TEST_F(CInspectorViewModelTest, shouldInspectFromThePressOfTheButtonUntilTheEnd)
{
    StartUpWithImages({"1.png", "2.png"}, true);
    CGate gate;
    HoldAt("2.png", gate);
    m_notice.Show(FolderHasNoImages{});

    m_viewModel.Start();
    // It counts as inspecting before the job had its turn.
    EXPECT_TRUE(m_viewModel.IsInspecting());
    EXPECT_FALSE(m_notice.IsVisible());
    gate.WaitForJob();
    QCoreApplication::processEvents();
    EXPECT_TRUE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetButtons(m_viewModel), "stop");
    EXPECT_EQ(GetStatus(), "검사 중");
    EXPECT_EQ(GetProgress(), "1 / 2");
    EXPECT_THAT(GetResults(), ElementsAre(SIZE_DIFFERS, std::nullopt));
    gate.Open();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings reinspect save");
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    EXPECT_EQ(GetProgress(), "2 / 2");
    EXPECT_THAT(GetResults(), Each(SIZE_DIFFERS));
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldFinishTheImageAtAStopAndGoOnAfterIt)
{
    StartUpWithImages({"1.png", "2.png", "3.png"});
    CGate gate;
    HoldAt("2.png", gate);

    m_viewModel.Start();
    gate.WaitForJob();
    m_viewModel.Stop();
    EXPECT_TRUE(m_viewModel.IsInspecting());
    gate.Open();
    FinishJobs();
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetStatus(), STOPPED);
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE, NO_REFERENCE, std::nullopt));

    m_reader.SetOnRead({});
    InspectAll();
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FOLDER / "1.png", FOLDER / "2.png", FOLDER / "3.png"));
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");

    // All images have a verdict now, so the next start begins with the first one.
    InspectAll();
    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(6));
}

TEST_F(CInspectorViewModelTest, shouldHearAStopAlthoughManyImagesEndedBeforeTheWindowGotToShowThem)
{
    constexpr size_t IMAGE_COUNT = 3000;
    std::vector<std::filesystem::path> names;
    for (size_t index = 0; index < IMAGE_COUNT; ++index)
    {
        names.emplace_back(std::format("{:04}.png", index));
    }
    StartUpWithImages(names);
    CGate gate;
    HoldAt("2000.png", gate);
    m_viewModel.Start();
    gate.WaitForJob();
    std::vector<std::string> steps;
    QObject::connect(&m_viewModel, &CInspectorViewModel::Changed, [this, &steps] { steps.push_back(GetProgress()); });
    const auto press = [this, &steps] {
        steps.emplace_back("stop pressed");
        m_viewModel.Stop();
    };
    QMetaObject::invokeMethod(&m_viewModel, press, Qt::QueuedConnection);

    QCoreApplication::processEvents();

    // One step for all images, so the stop does not wait for the window to show each of them.
    EXPECT_THAT(steps, ElementsAre("2000 / 3000", "stop pressed"));
    gate.Open();
    FinishJobs();
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetStatus(), STOPPED);
    EXPECT_EQ(GetProgress(), "2001 / 3000");
    EXPECT_EQ(m_selection.GetIndex(), 2000);
}

TEST_F(CInspectorViewModelTest, shouldHearAStopRightAfterTheStart)
{
    StartUpWithImages({"1.png"});
    CGate gate;
    m_jobThread.Post([&gate](std::stop_token) { gate.Pass(); }, [] {});
    m_viewModel.SetSensitivity(8);

    m_viewModel.Start();
    m_viewModel.Stop();
    gate.Open();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetStatus(), STOPPED);
    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
    EXPECT_THAT(GetResults(), ElementsAre(std::nullopt));
    // The stop is only for the inspection.
    EXPECT_THAT(m_settingsRepository.GetSaves(), SizeIs(1));
}

TEST_F(CInspectorViewModelTest, shouldNotInspectTwiceAtOnce)
{
    StartUpWithImages({"1.png"}, true);
    InspectAll();

    m_viewModel.Start();
    m_viewModel.Start();
    m_viewModel.Reinspect();
    FinishJobs();

    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(2));
}

TEST_F(CInspectorViewModelTest, shouldFollowTheInspectionAgainAfterTheNextStart)
{
    StartUpWithImages({"1.png", "2.png", "3.png"});
    InspectAll();
    m_selection.Select(0);

    InspectAll();

    EXPECT_EQ(m_selection.GetIndex(), 2);
}

TEST_F(CInspectorViewModelTest, shouldTellAboutUnreadableImagesAndShowTheFirstOne)
{
    StartUpWithImages({"1.png", "2.png", "3.png", "4.png"});
    m_reader.RemoveImage(FOLDER / "2.png");
    m_reader.RemoveImage(FOLDER / "3.png");

    InspectAll();
    EXPECT_EQ(GetNotice(), "이미지 2장을 읽지 못해 건너뛰었습니다. 나머지 2장은 검사했습니다.");
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");

    m_notice.InvokeAction();
    EXPECT_EQ(m_selection.GetIndex(), 1);
    EXPECT_FALSE(m_notice.IsVisible());
}

// The repeated judgement

TEST_F(CInspectorViewModelTest, shouldReplaceTheVerdictsWhenAllImagesWereJudgedAgain)
{
    StartUpWithImages({"1.png", "2.png"}, true);
    InspectAll();
    m_reader.RemoveImage(FOLDER / "1.png");
    m_viewModel.SetSensitivity(9);
    CGate gate;
    HoldAt("2.png", gate);
    m_notice.Show(FolderHasNoImages{});
    std::vector<std::string> steps;
    QObject::connect(&m_viewModel, &CInspectorViewModel::Changed, [this, &steps] { steps.push_back(GetProgress()); });

    m_viewModel.Reinspect();
    EXPECT_THAT(steps, ElementsAre("0 / 2"));
    gate.WaitForJob();
    QCoreApplication::processEvents();
    EXPECT_TRUE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetButtons(m_viewModel), "stop");
    EXPECT_EQ(GetStatus(), "검사 중");
    EXPECT_THAT(steps, ElementsAre("0 / 2", "0 / 2", "1 / 2"));
    EXPECT_THAT(GetResults(), Each(SIZE_DIFFERS));
    gate.Open();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_THAT(GetResults(), ElementsAre(UNREADABLE, SIZE_DIFFERS));
    EXPECT_EQ(GetStatus(), "2장을 다시 검사했습니다 · 민감도 9");
    EXPECT_EQ(GetProgress(), "2 / 2");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldLeaveNoButtonOfANoticeThatDoesNothingWhileImagesAreJudgedAgain)
{
    std::vector<std::string> requests;
    QObject::connect(&m_viewModel, &CInspectorViewModel::FolderDialogRequested, [&requests] { requests.emplace_back("folder"); });
    StartUpWithImages({"1.png"}, true);
    InspectAll();

    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});
    m_viewModel.SaveResults();
    FinishJobs();
    EXPECT_TRUE(m_notice.IsVisible());
    m_viewModel.Reinspect();
    EXPECT_FALSE(m_notice.IsVisible());
    FinishJobs();

    m_viewModel.SelectFolder(GetUrl("/images/empty"));
    FinishJobs();
    EXPECT_EQ(GetNotice(), NO_IMAGES);
    m_viewModel.Reinspect();
    EXPECT_FALSE(m_notice.IsVisible());
    m_notice.InvokeAction();
    EXPECT_THAT(requests, IsEmpty());
}

TEST_F(CInspectorViewModelTest, shouldKeepTheVerdictsWhenTheRepeatedJudgementIsStopped)
{
    StartUpWithImages({"1.png", "2.png", "3.png"}, true);
    CGate first;
    HoldAt("2.png", first);
    m_viewModel.Start();
    first.WaitForJob();
    m_viewModel.Stop();
    first.Open();
    FinishJobs();
    m_reader.RemoveImage(FOLDER / "1.png");
    CGate second;
    HoldAt("1.png", second);

    m_viewModel.Reinspect();
    second.WaitForJob();
    m_viewModel.Stop();
    second.Open();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_THAT(GetResults(), ElementsAre(SIZE_DIFFERS, SIZE_DIFFERS, std::nullopt));
    EXPECT_EQ(GetStatus(), "멈췄습니다.");
    // The number of inspected images is back in place of that of the repeated judgement.
    EXPECT_EQ(GetProgress(), "2 / 3");
}

// The summary

TEST_F(CInspectorViewModelTest, shouldSumUpTheVerdictsThatOccur)
{
    ShowList(MakeItems(3, std::nullopt, std::nullopt));
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 3장 · 검사함 0장");

    ShowList(Join({MakeItems(1, std::nullopt, NG), MakeItems(2, std::nullopt, std::nullopt)}));
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 3장 · 검사함 1장 · OK 0 · NG 1");

    ShowList(Join({MakeItems(4, std::nullopt, OK), MakeItems(3, std::nullopt, NG), MakeItems(2, std::nullopt, SIZE_DIFFERS), MakeItems(1, std::nullopt, UNREADABLE)}));
    EXPECT_EQ(m_viewModel.GetSummaryText().toStdString(), "이미지 10장 · 검사함 10장 · OK 4 · NG 3 · 판정 안 함 2 · 읽지 못함 1");
}

TEST_F(CInspectorViewModelTest, shouldShowTheRatesInWholePercentWithTheirNumbers)
{
    ShowList(Join({MakeItems(89, Truth::Defect, NG), MakeItems(4, Truth::Defect, OK), MakeItems(1, Truth::Good, NG), MakeItems(21, Truth::Good, OK)}));
    EXPECT_EQ(GetRates(m_viewModel), "96% (89/93) | 5% (1/22) | ");

    // A half is rounded up. Without good parts there is only one rate, which needs no reason.
    ShowList(Join({MakeItems(1, Truth::Defect, NG), MakeItems(7, Truth::Defect, OK)}));
    EXPECT_EQ(GetRates(m_viewModel), "13% (1/8) |  | ");

    ShowList(MakeItems(2, Truth::Good, OK));
    EXPECT_EQ(GetRates(m_viewModel), " | 0% (0/2) | ");
}

TEST_F(CInspectorViewModelTest, shouldTellWhyThereAreNoRates)
{
    // Images that could not be read say nothing about the reference, even when they come first.
    ShowList(Join({MakeItems(1, Truth::Defect, UNREADABLE), MakeItems(1, Truth::Defect, NO_REFERENCE), MakeItems(1, Truth::Good, std::nullopt)}));
    EXPECT_EQ(GetRates(m_viewModel), " |  | 검사 기준이 없어 비율을 계산하지 않습니다");

    ShowList(Join({MakeItems(1, std::nullopt, SIZE_DIFFERS), MakeItems(1, std::nullopt, OK)}));
    EXPECT_EQ(GetRates(m_viewModel), " |  | 정답을 알 수 없어 비율은 계산하지 않습니다");

    ShowList(Join({MakeItems(1, Truth::Defect, UNREADABLE), MakeItems(1, Truth::Good, std::nullopt)}));
    EXPECT_EQ(GetRates(m_viewModel), " |  | ");
}

TEST_F(CInspectorViewModelTest, shouldTellEveryChangeOfTheListAndOfTheReference)
{
    std::vector<std::string> changes;
    QObject::connect(&m_viewModel, &CInspectorViewModel::Changed, [this, &changes] { changes.push_back(GetProgress() + ": " + GetButtons(m_viewModel)); });

    ShowList(MakeItems(2, std::nullopt, std::nullopt));
    m_list.OnItemJudged(0, OK, Summarize(Join({MakeItems(1, std::nullopt, OK), MakeItems(1, std::nullopt, std::nullopt)})));
    QCoreApplication::processEvents();
    m_reference.SetInfo(Mode::Dataset, ReferenceInfo{.sName = "너트", .iImageCount = 20, .createdAt = NOW});

    EXPECT_THAT(changes, ElementsAre("0 / 2: mode folder start settings",
                                     "1 / 2: mode folder start settings save",
                                     "1 / 2: mode folder start settings reinspect save"));
}

// The results

TEST_F(CInspectorViewModelTest, shouldTellWhereTheResultsWereSaved)
{
    StartUpWithImages({"1.png"});
    m_viewModel.SaveResults();
    InspectAll();
    m_writer.SetWriteResult("/results/%1 너트.csv");

    m_viewModel.SaveResults();
    FinishJobs();

    // Before the inspection there was nothing to save.
    EXPECT_THAT(m_writer.GetWrites(), SizeIs(1));
    EXPECT_EQ(GetStatus(), "결과를 저장했습니다: /results/%1 너트.csv");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldTellThatTheResultsWereNotSavedAndSaveThemAgain)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});

    m_viewModel.SaveResults();
    FinishJobs();
    EXPECT_EQ(GetNotice(), "결과를 저장하지 못했습니다. 디스크의 남은 공간과 /results에 쓸 수 있는지 확인해 주세요.");
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE));

    m_writer.SetWriteResult("/results/2026-01-02_03-04-59.csv");
    m_notice.InvokeAction();
    FinishJobs();
    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_EQ(GetStatus(), "결과를 저장했습니다: /results/2026-01-02_03-04-59.csv");
}

TEST_F(CInspectorViewModelTest, shouldTakeOnlyTheNoticeAboutTheResultsAwayWhenTheyAreSaved)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});
    m_viewModel.SaveResults();
    FinishJobs();
    EXPECT_TRUE(m_notice.IsVisible());

    m_writer.SetWriteResult("/results/2026-01-02_03-04-59.csv");
    m_viewModel.SaveResults();
    FinishJobs();
    EXPECT_FALSE(m_notice.IsVisible());

    m_notice.Show(SettingsUnreadable{});
    m_viewModel.SaveResults();
    FinishJobs();
    EXPECT_TRUE(m_notice.IsVisible());
}

// The sensitivity

TEST_F(CInspectorViewModelTest, shouldShowAnotherSensitivityAtOnceAndSaveIt)
{
    StartUpWithImages({"1.png"});

    m_viewModel.SetSensitivity(8);
    EXPECT_EQ(m_viewModel.GetSensitivity(), 8);
    for (const int iOutside : {0, 11})
    {
        m_viewModel.SetSensitivity(iOutside);
        EXPECT_EQ(m_viewModel.GetSensitivity(), 8);
    }
    FinishJobs();

    ASSERT_THAT(m_settingsRepository.GetSaves(), SizeIs(1));
    EXPECT_EQ(m_settingsRepository.GetSaves()[0].sensitivity.GetLevel(), 8);
}

TEST_F(CInspectorViewModelTest, shouldOfferToJudgeAgainInsteadOfGoingOnWithAnotherSensitivity)
{
    StartUpWithImages({"1.png", "2.png", "3.png"}, true);
    InspectAndStopAt("2.png");
    EXPECT_EQ(GetStatus(), STOPPED);

    // This is the sensitivity that the verdicts have, so the inspection would go on.
    m_viewModel.SetSensitivity(7);
    EXPECT_EQ(GetStatus(), STOPPED);

    m_viewModel.SetSensitivity(8);
    EXPECT_EQ(GetStatus(), "민감도 8 · 「다시 검사」를 누르면 지금 목록을 판정합니다.");
}

TEST_F(CInspectorViewModelTest, shouldNotOfferToGoOnWithAnotherSensitivityWithoutAReferenceEither)
{
    StartUpWithImages({"1.png", "2.png", "3.png"});
    InspectAndStopAt("2.png");

    m_viewModel.SetSensitivity(8);

    EXPECT_FALSE(m_viewModel.CanReinspect());
    EXPECT_EQ(GetStatus(), "민감도 8");
    // The next inspection does begin with the first image.
    InspectAll();
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FOLDER / "1.png", FOLDER / "2.png", FOLDER / "1.png", FOLDER / "2.png", FOLDER / "3.png"));
}

TEST_F(CInspectorViewModelTest, shouldKeepTheStatusWhenTheSensitivityChangesBeforeAnyInspection)
{
    StartUp();

    m_viewModel.SetSensitivity(8);

    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
}

TEST_F(CInspectorViewModelTest, shouldChangeNeitherTheSensitivityNorTheFolderDuringAnInspection)
{
    StartUpWithImages({"1.png"});
    AddImages("/images/other", {"2.png"});

    m_viewModel.Start();
    m_viewModel.SetSensitivity(8);
    m_viewModel.SelectFolder(GetUrl("/images/other"));
    FinishJobs();

    EXPECT_EQ(m_viewModel.GetSensitivity(), 7);
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
}

// The buttons of the notices

TEST_F(CInspectorViewModelTest, shouldOpenTheWindowThatANoticeAsksFor)
{
    std::vector<std::string> requests;
    QObject::connect(&m_viewModel, &CInspectorViewModel::FolderDialogRequested, [&requests] { requests.emplace_back("folder"); });
    QObject::connect(&m_viewModel, &CInspectorViewModel::ReferenceDialogRequested, [&requests] { requests.emplace_back("reference"); });

    m_notice.Show(FolderHasNoImages{});
    m_notice.InvokeAction();
    m_notice.Show(ReferenceUnreadable{.mode = Mode::Dataset});
    m_notice.InvokeAction();
    m_notice.Show(LastFolderMissing{.folder = FOLDER});
    m_notice.InvokeAction();
    m_notice.Show(SettingsUnreadable{});
    m_notice.InvokeAction();

    EXPECT_THAT(requests, ElementsAre("folder", "reference", "folder"));
    EXPECT_FALSE(m_notice.IsVisible());
}

// Unexpected errors

TEST_F(CInspectorViewModelTest, shouldKeepTheVerdictsAndGoOnAfterAnUnexpectedError)
{
    StartUpWithImages({"1.png", "2.png"});
    m_reader.SetOnRead([](const std::filesystem::path& file) {
        if (file.filename() == "2.png")
        {
            throw std::runtime_error{"broken"};
        }
    });

    InspectAll();
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_TRUE(m_notice.IsError());
    EXPECT_EQ(GetStatus(), "멈췄습니다.");
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE, std::nullopt));
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings save");
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(HasSubstr("inspection_started"), HasSubstr("inspection_finished"), "[error] unexpected_error cause=broken"));

    m_reader.SetOnRead({});
    InspectAll();
    EXPECT_THAT(GetResults(), Each(NO_REFERENCE));
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelTest, shouldShowTheListAgainAfterAnUnexpectedErrorOfTheRepeatedJudgement)
{
    StartUpWithImages({"1.png", "2.png"}, true);
    InspectAll();
    m_reader.SetOnRead([](const std::filesystem::path&) { throw std::runtime_error{"broken"}; });

    m_viewModel.Reinspect();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_THAT(GetResults(), Each(SIZE_DIFFERS));
    EXPECT_EQ(GetProgress(), "2 / 2");
}

TEST_F(CInspectorViewModelTest, shouldLetTheListBeUsedAfterAnUnexpectedErrorOfAFolder)
{
    StartUpWithImages({"1.png"});
    m_lister.SetOnList([] { throw std::runtime_error{"broken"}; });

    m_viewModel.SelectFolder(GetUrl("/images/other"));
    FinishJobs();

    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings");
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
}

// A new reference

TEST_F(CInspectorViewModelTest, shouldTellAboutANewReferenceAndLeaveTheVerdictsAsTheyAre)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    const std::filesystem::path normalFolder = "/images/normal";
    AddNuts(normalFolder, 22);
    m_reader.RemoveImage(normalFolder / "1.png");
    m_reader.RemoveImage(normalFolder / "2.png");

    m_reference.Create(QStringLiteral("너트"), GetUrl(normalFolder));
    FinishJobs();

    EXPECT_EQ(GetStatus(), "검사 기준을 만들었습니다: 너트 (정상 이미지 20장). 읽지 못했거나 부품을 찾지 못한 2장은 뺐습니다. 「다시 검사」를 누르면 지금 목록을 판정합니다.");
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE));
    EXPECT_EQ(GetButtons(m_viewModel), "mode folder start settings reinspect save");
}

TEST_F(CInspectorViewModelTest, shouldNotOfferToJudgeAgainWhenNothingWasInspected)
{
    StartUpWithImages({"1.png"}, true);

    emit m_reference.Created(QStringLiteral("검사 기준을 만들었습니다: 너트 (정상 이미지 20장)."));

    EXPECT_EQ(GetStatus(), "검사 기준을 만들었습니다: 너트 (정상 이미지 20장).");
}

TEST_F(CInspectorViewModelTest, shouldTakeOnlyTheNoticeAboutTheReferenceOfTheModeAwayWhenThereIsANewOne)
{
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});
    StartUp();
    EXPECT_EQ(GetNotice(), "데이터셋 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요.");

    emit m_reference.Created(QStringLiteral("검사 기준을 만들었습니다: 너트 (정상 이미지 20장)."));
    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_EQ(GetStatus(), "검사 기준을 만들었습니다: 너트 (정상 이미지 20장).");

    for (const Notice& other : std::vector<Notice>{ReferenceUnreadable{.mode = Mode::Live}, SettingsUnreadable{}})
    {
        m_notice.Show(other);
        emit m_reference.Created(QStringLiteral("검사 기준을 만들었습니다: 너트 (정상 이미지 20장)."));
        EXPECT_TRUE(m_notice.IsVisible());
    }
}

TEST_F(CInspectorViewModelTest, shouldTellThatAReferenceWasCancelledButNotThatItFailed)
{
    StartUpWithImages({"1.png"});
    InspectAll();

    // The window for the reference shows this problem itself.
    m_reference.Create(QStringLiteral("너트"), GetUrl(FOLDER));
    FinishJobs();
    EXPECT_NE(m_reference.GetErrorText(), QString{});
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");

    m_reference.Create(QStringLiteral("너트"), GetUrl(FOLDER));
    m_reference.Cancel();
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    FinishJobs();
    EXPECT_EQ(GetStatus(), "검사 기준 만들기를 취소했습니다. 전에 쓰던 검사 기준은 그대로입니다.");
    EXPECT_FALSE(m_notice.IsVisible());
}

// The two modes

static const CameraDescriptor CAMERA_1{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-2", .sTableName = "2MP_1"};
static const CameraDescriptor CAMERA_2{.sSerialNumber = "SERIAL2", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
static const std::string CAMERAS_FOUND = "카메라 2대를 찾았습니다.";

/**
 * @brief The program built with the camera SDK, on a network with two cameras.
 */
class CInspectorViewModelLiveTest : public CInspectorViewModelTest
{
protected:
    CInspectorViewModelLiveTest()
        : CInspectorViewModelTest{true}
    {
        m_cameraGateway.SetFindResult({{CAMERA_1, CAMERA_2}});
    }

    /** @brief Save the settings of a person who left the program in a mode. */
    void LeaveIn(Mode mode, const std::optional<std::filesystem::path>& folder = std::nullopt, const std::optional<std::string>& cameraSerial = std::nullopt)
    {
        m_settingsRepository.SetLoadResult(Settings{.mode = mode, .datasetFolder = folder, .cameraSerial = cameraSerial, .sensitivity = {}});
    }

    /** @brief Start the program without a folder, change to the live mode, and wait until the search for cameras has ended. */
    void StartUpInTheLiveMode()
    {
        StartUp();
        m_viewModel.SetLiveMode(true);
        FinishJobs();
    }

    /** @brief Hold every search for cameras until the gate is open. */
    void HoldSearchAt(CGate& gate)
    {
        m_cameraGateway.SetOnFind([&gate](const std::stop_token&) { gate.Pass(); });
    }

    /** @brief Fill the list of the live mode with images that were captured without a reference. No job may run meanwhile. */
    void Capture(const std::vector<std::string>& names)
    {
        EXPECT_EQ(m_liveSession.BeginRun(m_liveBasis.Get()), 0);
        for (const std::string& sName : names)
        {
            const std::filesystem::path file = std::filesystem::path{"/captures/2MP_1"} / sName;
            m_reader.SetImage(file, cv::Mat::zeros(IMAGE_SIZE, CV_8UC1));
            m_liveSession.Append({.file = file, .sName = sName, .truth = std::nullopt, .capturedAt = NOW, .result = NO_REFERENCE});
        }

        QCoreApplication::processEvents();
    }

    std::string GetCaption() const
    {
        return m_selection.GetCaption().toStdString();
    }
};

static const std::string DATASET_REFERENCE_UNREADABLE = "데이터셋 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요.";
static const std::string LIVE_REFERENCE_UNREADABLE = "실시간 캡처 모드의 검사 기준을 읽지 못했습니다. 다시 만들어 주세요.";
static const std::string CAMERA_NOT_FOUND = "카메라를 찾지 못했습니다. 카메라의 전원과 케이블을 확인해 주세요. macOS의 시스템 설정 > 개인정보 보호 및 보안 > 로컬 네트워크에서 이 프로그램이 허용되어 있는지도 확인해 주세요.";
static const std::string TRUTH_UNKNOWN = " |  | 정답을 알 수 없어 비율은 계산하지 않습니다";

TEST_F(CInspectorViewModelLiveTest, shouldShowTheListOfEachModeAsItWasLeft)
{
    StartUpWithImages({"1.png", "2.png", "3.png"});
    InspectAndStopAt("2.png");
    m_selection.Select(0);
    Capture({"1.bmp", "2.bmp"});

    m_viewModel.SetLiveMode(true);
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(m_viewModel.GetList(), &m_liveList);
    EXPECT_EQ(GetCaption(), "2MP_1 · 2.bmp · 03:04:59");
    EXPECT_EQ(GetSummary(), "찍은 이미지 2장 · 판정 안 함 2");
    EXPECT_EQ(GetRates(m_viewModel), TRUTH_UNKNOWN);
    EXPECT_EQ(GetProgress(), "찍은 이미지 2장");
    EXPECT_EQ(GetStatus(), "");
    m_selection.Select(0);

    m_viewModel.SetLiveMode(false);
    EXPECT_FALSE(m_viewModel.IsLiveMode());
    EXPECT_EQ(m_viewModel.GetList(), &m_list);
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE, NO_REFERENCE, std::nullopt));
    EXPECT_EQ(GetCaption(), "2.png");
    EXPECT_EQ(GetSummary(), "이미지 3장 · 검사함 2장 · 판정 안 함 2");
    EXPECT_EQ(GetProgress(), "2 / 3");
    // What it said before is gone, although the list is as it was.
    EXPECT_EQ(GetStatus(), "");

    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetCaption(), "2MP_1 · 2.bmp · 03:04:59");
    EXPECT_EQ(GetSummary(), "찍은 이미지 2장 · 판정 안 함 2");
}

TEST_F(CInspectorViewModelLiveTest, shouldShowAnEmptyListBeforeTheFirstCapture)
{
    StartUpWithImages({"1.png"}, true);
    InspectAll();

    m_viewModel.SetLiveMode(true);
    FinishJobs();

    EXPECT_EQ(m_selection.GetIndex(), -1);
    EXPECT_EQ(GetSummary(), "찍은 이미지 0장");
    EXPECT_EQ(GetRates(m_viewModel), TRUTH_UNKNOWN);
    EXPECT_EQ(GetProgress(), "찍은 이미지 0장");
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings");
}

TEST_F(CInspectorViewModelLiveTest, shouldAskForAFolderAgainInTheDatasetModeWithoutOne)
{
    StartUp();

    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetStatus(), "");

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
}

TEST_F(CInspectorViewModelLiveTest, shouldSumUpTheVerdictsOfCapturedImages)
{
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    std::vector<std::string> changes;
    QObject::connect(&m_viewModel, &CInspectorViewModel::Changed, [this, &changes] { changes.push_back(GetSummary()); });
    std::vector<InspectionItem> items = Join({MakeItems(4, std::nullopt, OK), MakeItems(3, std::nullopt, NG)});

    m_liveList.OnListReplaced(items, Summarize(items));
    QCoreApplication::processEvents();
    items.push_back(MakeItem(std::nullopt, NG));
    m_liveList.OnItemAppended(items.back(), Summarize(items));
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, ElementsAre("찍은 이미지 7장 · OK 4 · NG 3", "찍은 이미지 8장 · OK 4 · NG 4"));
    EXPECT_EQ(GetRates(m_viewModel), TRUTH_UNKNOWN);
}

TEST_F(CInspectorViewModelLiveTest, shouldTellOfAnotherListOnlyWhenTheModeChanges)
{
    StartUpWithImages({"1.png", "2.png"}, true);
    std::vector<CInspectionListModel*> lists;
    QObject::connect(&m_viewModel, &CInspectorViewModel::ModeChanged, [this, &lists] { lists.push_back(m_viewModel.GetList()); });

    InspectAll();
    m_viewModel.Reinspect();
    FinishJobs();
    m_viewModel.SetLiveMode(false);
    EXPECT_THAT(lists, IsEmpty());

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    EXPECT_THAT(lists, ElementsAre(&m_liveList, &m_list));
}

TEST_F(CInspectorViewModelLiveTest, shouldShowTheOtherListBeforeItSelectsAnImageThere)
{
    StartUpWithImages({"1.png"});
    Capture({"1.bmp"});
    std::vector<std::string> changes;
    QObject::connect(&m_viewModel, &CInspectorViewModel::ModeChanged, [&changes] { changes.emplace_back("list"); });
    QObject::connect(&m_selection, &CSelectionViewModel::Changed, [&changes] { changes.emplace_back("image"); });

    m_viewModel.SetLiveMode(true);

    EXPECT_THAT(changes, ElementsAre("list", "image"));
}

TEST_F(CInspectorViewModelLiveTest, shouldNotChangeTheModeDuringAnInspection)
{
    StartUpWithImages({"1.png"});

    m_viewModel.Start();
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_FALSE(m_viewModel.IsLiveMode());
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());

    m_viewModel.SetLiveMode(true);
    EXPECT_TRUE(m_viewModel.IsLiveMode());
}

TEST_F(CInspectorViewModelLiveTest, shouldJudgeTheListOfTheLiveModeAgain)
{
    m_referenceRepository.SetLoadResult(Mode::Live, MakeSampleReference("너트 (카메라)"));
    StartUpWithImages({"1.png"});
    InspectAll();
    Capture({"1.bmp", "2.bmp"});
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings reinspect save");

    m_viewModel.Reinspect();
    EXPECT_EQ(GetProgress(), "0 / 2");
    FinishJobs();

    EXPECT_THAT(::GetResults(m_liveList.GetItems()), ElementsAre(SIZE_DIFFERS, SIZE_DIFFERS));
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE));
    EXPECT_EQ(GetStatus(), "2장을 다시 검사했습니다 · 민감도 7");
    EXPECT_EQ(GetProgress(), "찍은 이미지 2장");
}

TEST_F(CInspectorViewModelLiveTest, shouldSaveTheResultsOfTheModeOnTheScreen)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    Capture({"1.bmp", "2.bmp"});

    m_viewModel.SetLiveMode(true);
    m_viewModel.SaveResults();
    m_viewModel.SetLiveMode(false);
    m_viewModel.SaveResults();
    FinishJobs();

    ASSERT_THAT(m_writer.GetWrites(), SizeIs(2));
    EXPECT_THAT(m_writer.GetWrites()[0].rows, ElementsAre(Field(&ResultRow::image, "/captures/2MP_1/1.bmp"), Field(&ResultRow::image, "/captures/2MP_1/2.bmp")));
    EXPECT_THAT(m_writer.GetWrites()[1].rows, ElementsAre(Field(&ResultRow::image, FOLDER / "1.png")));
}

TEST_F(CInspectorViewModelLiveTest, shouldTellAboutSavedResultsOnlyInTheirMode)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    Capture({"1.bmp", "2.bmp"});

    m_viewModel.SaveResults();
    m_viewModel.SetLiveMode(true);
    m_notice.Show(ResultNotSaved{.folder = "/results"});
    FinishJobs();
    EXPECT_THAT(m_writer.GetWrites(), SizeIs(1));
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
    // This one is about the results of the live mode.
    EXPECT_TRUE(m_notice.IsVisible());

    m_viewModel.SetLiveMode(false);
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});
    m_viewModel.SaveResults();
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_FALSE(m_notice.IsVisible());

    // The button of the notice saves the list on the screen, so the notice waits for the right one.
    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), "결과를 저장하지 못했습니다. 디스크의 남은 공간과 /results에 쓸 수 있는지 확인해 주세요.");
    m_notice.InvokeAction();
    FinishJobs();
    ASSERT_THAT(m_writer.GetWrites(), SizeIs(3));
    EXPECT_THAT(m_writer.GetWrites()[2].rows, SizeIs(1));
}

TEST_F(CInspectorViewModelLiveTest, shouldForgetThatResultsWereNotSavedWhenTheyWereSavedAfterAll)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});

    m_viewModel.SaveResults();
    m_jobThread.Post([this](std::stop_token) { m_writer.SetWriteResult("/results/2026-01-02_03-04-59.csv"); }, [] {});
    m_viewModel.SaveResults();
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    ASSERT_THAT(m_writer.GetWrites(), SizeIs(2));

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), "");
    EXPECT_EQ(GetStatus(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldLookOnlyAtTheListOnTheScreenWhenTheSensitivityChanges)
{
    StartUpWithImages({"1.png"});
    InspectAll();
    m_viewModel.SetLiveMode(true);

    m_viewModel.SetSensitivity(8);
    EXPECT_EQ(GetStatus(), "");

    FinishJobs();
    Capture({"1.bmp"});
    m_viewModel.SetSensitivity(9);
    EXPECT_EQ(GetStatus(), "민감도 9");

    // Both modes have the same one.
    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(m_viewModel.GetSensitivity(), 9);
}

TEST_F(CInspectorViewModelLiveTest, shouldTakeTheNoticeAwayWithTheMode)
{
    StartUp();

    for (const bool bLive : {true, false})
    {
        m_notice.Show(SettingsUnreadable{});
        m_viewModel.SetLiveMode(bLive);
        EXPECT_FALSE(m_notice.IsVisible());
    }
}

// The mode of the last time

TEST_F(CInspectorViewModelLiveTest, shouldSaveTheMode)
{
    StartUp();

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    FinishJobs();

    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Field(&Settings::mode, Mode::Live), Field(&Settings::mode, Mode::Dataset)));
}

TEST_F(CInspectorViewModelLiveTest, shouldStartInTheModeOfTheLastTime)
{
    AddImages(FOLDER, {"1.png", "2.png"});
    LeaveIn(Mode::Live, FOLDER);
    m_referenceRepository.SetLoadResult(Mode::Dataset, MakeSampleReference("너트"));
    m_referenceRepository.SetLoadResult(Mode::Live, MakeSampleReference("너트 (카메라)"));

    StartUp();
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(m_viewModel.GetList(), &m_liveList);
    EXPECT_EQ(m_reference.GetName().toStdString(), "너트 (카메라)");
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings");
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
    EXPECT_FALSE(m_notice.IsVisible());

    // The images of the folder are there too.
    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/nuts");
    EXPECT_EQ(GetSummary(), "이미지 2장 · 검사함 0장");
    EXPECT_EQ(m_reference.GetName().toStdString(), "너트");
    EXPECT_EQ(GetStatus(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldStartInTheWorkspaceOfTheLastTime)
{
    m_settingsRepository.SetLoadResult(Settings{.mode = Mode::Live, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = {}, .workspace = Workspace::Camera});
    std::atomic<int> iSearches = 0;
    m_cameraGateway.SetOnFind([&iSearches](const std::stop_token&) { ++iSearches; });

    m_viewModel.StartUp();
    EXPECT_FALSE(m_workspace.IsCamera());
    FinishJobs();

    EXPECT_TRUE(m_workspace.IsCamera());
    // The live mode, which is behind it, asks for the cameras too.
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(iSearches, 1);
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
}

TEST_F(CInspectorViewModelLiveTest, shouldKeepTheModeThatWasChosenBeforeTheStartEnded)
{
    LeaveIn(Mode::Dataset);

    m_viewModel.StartUp();
    m_viewModel.SetLiveMode(true);
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    FinishJobs();

    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Field(&Settings::mode, Mode::Live)));
}

TEST_F(CInspectorViewModelLiveTest, shouldKeepTheDatasetModeWhenItWasChosenBeforeTheStartEnded)
{
    AddImages(FOLDER, {"1.png"});
    LeaveIn(Mode::Live, FOLDER);

    m_viewModel.StartUp();
    // The window shows this mode until it knows better, but a person can ask for it all the same.
    m_viewModel.SetLiveMode(false);
    // Nobody knows yet whether there is a folder.
    EXPECT_EQ(GetStatus(), "");
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetSummary(), "이미지 1장 · 검사함 0장");
    EXPECT_EQ(GetStatus(), "");
    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Field(&Settings::mode, Mode::Dataset)));
}

// The references of the two modes

TEST_F(CInspectorViewModelLiveTest, shouldTellAboutAnUnreadableReferenceWhenItsModeIsChosenForTheFirstTime)
{
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"broken"});

    StartUp();
    EXPECT_EQ(GetNotice(), "");
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(HasSubstr("reference_unreadable mode=live")));

    // A new reference of the dataset mode changes nothing for the live mode.
    emit m_reference.Created(QStringLiteral("검사 기준을 만들었습니다: 너트 (정상 이미지 20장)."));
    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetNotice(), LIVE_REFERENCE_UNREADABLE);

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), "");
    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetNotice(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldTellAboutBothUnreadableReferencesOneAfterTheOther)
{
    LeaveIn(Mode::Live);
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"broken"});

    StartUp();
    EXPECT_EQ(GetNotice(), LIVE_REFERENCE_UNREADABLE);

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), DATASET_REFERENCE_UNREADABLE);

    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetNotice(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldTellAboutTheReferenceOfTheModeThatWasChosenBeforeTheStartEnded)
{
    LeaveIn(Mode::Dataset);
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"broken"});

    m_viewModel.StartUp();
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_EQ(GetNotice(), LIVE_REFERENCE_UNREADABLE);

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), DATASET_REFERENCE_UNREADABLE);
}

TEST_F(CInspectorViewModelLiveTest, shouldMakeTheReferenceOfTheModeOnTheScreen)
{
    LeaveIn(Mode::Live);
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"broken"});
    AddNuts("/captures/normal", 20);
    StartUp();
    Capture({"1.bmp"});
    EXPECT_EQ(GetNotice(), LIVE_REFERENCE_UNREADABLE);

    m_reference.Create(QStringLiteral("너트 (카메라)"), GetUrl("/captures/normal"));
    FinishJobs();
    ASSERT_THAT(m_referenceRepository.GetSaves(), SizeIs(1));
    EXPECT_EQ(m_referenceRepository.GetSaves()[0].mode, Mode::Live);
    EXPECT_EQ(m_reference.GetName().toStdString(), "너트 (카메라)");
    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_EQ(GetStatus(), "검사 기준을 만들었습니다: 너트 (카메라) (정상 이미지 20장). 「다시 검사」를 누르면 지금 목록을 판정합니다.");
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings reinspect save");

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(m_reference.GetName().toStdString(), "");
}

// A person can use the window before the start of the program has ended, while it still shows the dataset mode.

TEST_F(CInspectorViewModelLiveTest, shouldNotTellThatAReferenceIsUnreadableWhenThereIsANewOne)
{
    LeaveIn(Mode::Live);
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});
    AddNuts("/images/normal", 20);

    m_viewModel.StartUp();
    m_reference.Create(QStringLiteral("너트"), GetUrl("/images/normal"));
    FinishJobs();
    EXPECT_TRUE(m_viewModel.IsLiveMode());

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(m_reference.GetName().toStdString(), "너트");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelLiveTest, shouldTellThatAReferenceIsUnreadableAlthoughThereIsAnotherFolder)
{
    LeaveIn(Mode::Live);
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"broken"});
    AddImages(FOLDER, {"1.png"});

    m_viewModel.StartUp();
    m_viewModel.SelectFolder(GetUrl(FOLDER));
    FinishJobs();
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetNotice(), "");

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetSummary(), "이미지 1장 · 검사함 0장");
    EXPECT_EQ(GetNotice(), DATASET_REFERENCE_UNREADABLE);
}

// The image folder and the other mode

TEST_F(CInspectorViewModelLiveTest, shouldNotTellInTheLiveModeWhatWasFoundInAFolder)
{
    StartUpWithImages({"1.png"});
    Capture({"1.bmp"});
    AddImages("/images/other", {"2.png", "3.png"});

    m_viewModel.SelectFolder(GetUrl("/images/other"));
    m_viewModel.SetLiveMode(true);
    m_notice.Show(SettingsUnreadable{});
    EXPECT_EQ(GetButtons(m_viewModel), "mode live settings");
    FinishJobs();
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
    EXPECT_TRUE(m_notice.IsVisible());
    EXPECT_EQ(GetProgress(), "찍은 이미지 1장");
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings save");

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(m_viewModel.GetDatasetFolder().toStdString(), "/images/other");
    EXPECT_EQ(GetProgress(), "0 / 2");
    EXPECT_EQ(GetStatus(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldTellInTheDatasetModeThatAFolderHasNoImages)
{
    StartUp();

    m_viewModel.SelectFolder(GetUrl("/images/empty"));
    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_FALSE(m_notice.IsVisible());

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetNotice(), NO_IMAGES);
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");

    // Only once.
    m_viewModel.SetLiveMode(true);
    EXPECT_FALSE(m_notice.IsVisible());
    m_viewModel.SetLiveMode(false);
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelLiveTest, shouldForgetTheEmptyFolderWhenTheNextOneHasImages)
{
    StartUp();
    AddImages("/images/other", {"1.png"});

    m_viewModel.SelectFolder(GetUrl("/images/empty"));
    m_viewModel.SelectFolder(GetUrl("/images/other"));
    m_viewModel.SetLiveMode(true);
    FinishJobs();

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetProgress(), "0 / 1");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelLiveTest, shouldGoToTheDatasetModeToReplaceAMissingFolder)
{
    LeaveIn(Mode::Live, "/missing");
    std::vector<bool> modes;
    QObject::connect(&m_viewModel, &CInspectorViewModel::FolderDialogRequested, [this, &modes] { modes.push_back(m_viewModel.IsLiveMode()); });
    StartUp();
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    EXPECT_EQ(GetNotice(), "마지막에 쓴 이미지 폴더를 찾지 못했습니다: /missing");

    m_notice.InvokeAction();

    EXPECT_THAT(modes, ElementsAre(false));
    EXPECT_TRUE(m_viewModel.CanSelectFolder());
}

// The cameras

TEST_F(CInspectorViewModelLiveTest, shouldNeedACameraToStart)
{
    StartUp();
    CGate gate;
    HoldSearchAt(gate);

    m_viewModel.SetLiveMode(true);
    EXPECT_EQ(GetButtons(m_viewModel), "mode live settings");
    EXPECT_EQ(GetStatus(), "");
    gate.Open();
    FinishJobs();
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings");
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);

    m_cameraGateway.SetOnFind({});
    m_cameraGateway.SetFindResult({});
    m_cameras.Find();
    EXPECT_EQ(GetButtons(m_viewModel), "mode live settings");
    FinishJobs();
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera settings");
    EXPECT_EQ(GetStatus(), "");
}

TEST_F(CInspectorViewModelLiveTest, shouldInspectTheFolderDuringTheSearch)
{
    StartUpWithImages({"1.png", "2.png"});
    m_cameraGateway.SetFindResult({});
    CGate gate;
    HoldSearchAt(gate);
    m_viewModel.SetLiveMode(true);
    gate.WaitForJob();

    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetButtons(m_viewModel), "mode live folder start settings");
    m_viewModel.Start();
    FinishJobsDuringSearch();
    EXPECT_TRUE(m_cameras.IsSearching());
    EXPECT_THAT(GetResults(), Each(NO_REFERENCE));
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");

    // Nobody in this mode waits for a camera.
    gate.Open();
    FinishJobs();
    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelLiveTest, shouldKeepTellingAboutTheFolderWhenTheCameraWorkspaceSearches)
{
    StartUpWithImages({"1.png"});
    CGate inspectionGate;
    HoldAt("1.png", inspectionGate);
    CGate searchGate;
    HoldSearchAt(searchGate);
    m_viewModel.Start();
    inspectionGate.WaitForJob();

    m_workspace.Show(true);
    searchGate.WaitForJob();
    EXPECT_EQ(GetStatus(), "검사 중");
    EXPECT_EQ(GetButtons(m_viewModel), "stop");

    inspectionGate.Open();
    FinishJobsDuringSearch();
    EXPECT_TRUE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    EXPECT_EQ(GetButtons(m_viewModel), "mode live folder start settings save");

    searchGate.Open();
    FinishJobs();
    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
}

TEST_F(CInspectorViewModelLiveTest, shouldNotCountTheCamerasInTheDatasetMode)
{
    StartUp();

    m_viewModel.SetLiveMode(true);
    m_viewModel.SetLiveMode(false);
    FinishJobs();

    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "이미지 폴더를 고르면 시작할 수 있습니다.");
}

TEST_F(CInspectorViewModelLiveTest, shouldForgetWhatWasDoneBeforeTheSearch)
{
    StartUpInTheLiveMode();
    Capture({"1.bmp"});
    m_viewModel.SaveResults();
    FinishJobs();
    ASSERT_THAT(GetStatus(), HasSubstr("결과를 저장했습니다"));

    // Another camera is no search.
    m_cameras.Select(1);
    EXPECT_THAT(GetStatus(), HasSubstr("결과를 저장했습니다"));

    m_cameras.Find();
    EXPECT_EQ(GetStatus(), "");
    FinishJobs();
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
}

TEST_F(CInspectorViewModelLiveTest, shouldSearchAgainWithTheButtonOfTheNotice)
{
    m_cameraGateway.SetFindResult({});
    StartUpInTheLiveMode();
    EXPECT_EQ(GetNotice(), CAMERA_NOT_FOUND);

    m_cameraGateway.SetFindResult({{CAMERA_1}});
    m_notice.InvokeAction();
    EXPECT_TRUE(m_cameras.IsSearching());
    FinishJobs();

    EXPECT_FALSE(m_notice.IsVisible());
    EXPECT_EQ(GetStatus(), "카메라 1대를 찾았습니다.");
}

TEST_F(CInspectorViewModelLiveTest, shouldNeitherTellNorSearchDuringAnInspection)
{
    m_referenceRepository.SetLoadResult(Mode::Live, MakeSampleReference("너트 (카메라)"));
    StartUp();
    Capture({"1.bmp"});
    m_viewModel.SetLiveMode(true);
    CGate gate;
    m_reader.SetOnRead([&gate](const std::filesystem::path&) { gate.Pass(); });

    m_viewModel.Reinspect();
    WaitForJobs(m_searchThread);
    QCoreApplication::processEvents();
    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "검사 중");
    EXPECT_EQ(GetButtons(m_viewModel), "stop");

    m_notice.Show(CameraNotFound{});
    m_notice.InvokeAction();
    EXPECT_FALSE(m_cameras.IsSearching());
    gate.Open();
    FinishJobs();
    EXPECT_EQ(GetStatus(), "1장을 다시 검사했습니다 · 민감도 5");
}

TEST_F(CInspectorViewModelLiveTest, shouldNotStartWhileTheListOfTheFolderIsOnItsWay)
{
    StartUp();
    AddImages(FOLDER, {"1.png"});
    CGate gate;
    m_lister.SetOnList([&gate] { gate.Pass(); });

    m_viewModel.SelectFolder(GetUrl(FOLDER));
    gate.WaitForJob();
    m_viewModel.SetLiveMode(true);
    WaitForJobs(m_searchThread);
    QCoreApplication::processEvents();
    EXPECT_EQ(m_cameras.GetSelected(), CAMERA_1);
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera settings");

    gate.Open();
    FinishJobs();
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings");
}

TEST_F(CInspectorViewModelLiveTest, shouldSearchAtTheStartWhenThatWasTheModeOfTheLastTime)
{
    LeaveIn(Mode::Live, std::nullopt, CAMERA_2.sSerialNumber);

    m_viewModel.StartUp();
    FinishJobsDuringSearch();
    EXPECT_TRUE(m_viewModel.IsLiveMode());
    FinishJobs();

    EXPECT_EQ(m_cameras.GetSelected(), CAMERA_2);
    EXPECT_EQ(GetStatus(), CAMERAS_FOUND);
    // The program selected it, which is no reason to save it.
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
}

TEST_F(CInspectorViewModelLiveTest, shouldNotSearchAtTheStartInTheDatasetMode)
{
    LeaveIn(Mode::Dataset, std::nullopt, CAMERA_2.sSerialNumber);
    std::atomic<int> iSearches = 0;
    m_cameraGateway.SetOnFind([&iSearches](const std::stop_token&) { ++iSearches; });

    StartUp();
    EXPECT_EQ(iSearches, 0);

    m_viewModel.SetLiveMode(true);
    FinishJobs();
    EXPECT_EQ(iSearches, 1);
    EXPECT_EQ(m_cameras.GetSelected(), CAMERA_2);
}

TEST_F(CInspectorViewModelLiveTest, shouldKeepWhatTheSearchToldBeforeTheStartEnded)
{
    LeaveIn(Mode::Live, FOLDER);
    AddImages(FOLDER, {"1.png"});
    m_cameraGateway.SetFindResult({});
    std::atomic<int> iSearches = 0;
    m_cameraGateway.SetOnFind([&iSearches](const std::stop_token&) { ++iSearches; });
    CGate gate;
    m_lister.SetOnList([&gate] { gate.Pass(); });

    m_viewModel.StartUp();
    gate.WaitForJob();
    m_viewModel.SetLiveMode(true);
    WaitForJobs(m_searchThread);
    QCoreApplication::processEvents();
    EXPECT_EQ(GetNotice(), CAMERA_NOT_FOUND);
    gate.Open();
    FinishJobs();

    EXPECT_EQ(GetNotice(), CAMERA_NOT_FOUND);
    EXPECT_EQ(iSearches, 1);
    m_viewModel.SetLiveMode(false);
    EXPECT_EQ(GetSummary(), "이미지 1장 · 검사함 0장");
}

// The capture

static const std::string CAPTURE_FOLDER = "/captures/2026-01-02_03-04-59/2MP_1";
static const std::string CAPTURE_STOPPED = "멈췄습니다. 이미지 저장: /captures/2026-01-02_03-04-59/2MP_1";
static const CameraError NO_ANSWER{.kind = CameraErrorKind::TimedOut, .sCause = "no answer"};

/** @brief Make what the camera sees, which is nothing. */
static cv::Mat MakeCapturedImage()
{
    return {IMAGE_SIZE, CV_8UC1, cv::Scalar{0}};
}

/**
 * @brief The program in the live mode, with two cameras of which the search selected the first one.
 */
class CInspectorViewModelCaptureTest : public CInspectorViewModelLiveTest
{
protected:
    void SetUp() override
    {
        StartUpInTheLiveMode();
    }

    /** @brief Hold the capture before each image, with the light on, until the gate of the image is open. There is no image without a gate. */
    void HoldImages(std::vector<CGate>& gates)
    {
        m_cameraGateway.SetAnswers({.onWait = [&gates](size_t number) {
            gates.at(number - 1).Pass();
            return MakeCapturedImage();
        }});
    }

    /** @brief Wait until the capture is held before an image and the window shows everything until then. */
    void WaitForImage(CGate& gate)
    {
        gate.WaitForJob();
        QCoreApplication::processEvents();
    }

    /** @brief Capture images until the camera gives no more. */
    void CaptureUntilNoneArrives(size_t imageCount)
    {
        m_cameraGateway.SetAnswers({.onWait = [imageCount](size_t number) -> std::expected<cv::Mat, CameraError> {
            if (number > imageCount)
            {
                return std::unexpected{NO_ANSWER};
            }

            return MakeCapturedImage();
        }});
        m_viewModel.Start();
        FinishJobs();
    }
};

TEST_F(CInspectorViewModelCaptureTest, shouldTellWhatItDoesFromThePressOfTheButtonUntilTheStop)
{
    CGate connection;
    m_cameraGateway.SetOnConnect([&connection](const std::stop_token&) { connection.Pass(); });
    std::vector<CGate> images(1);
    HoldImages(images);

    m_viewModel.Start();
    ASSERT_TRUE(m_viewModel.IsInspecting());
    connection.WaitForJob();
    QCoreApplication::processEvents();
    EXPECT_EQ(GetStatus(), "카메라에 연결하는 중");
    EXPECT_EQ(GetButtons(m_viewModel), "stop");
    EXPECT_FALSE(m_viewModel.IsLightOn());

    connection.Open();
    WaitForImage(images[0]);
    EXPECT_EQ(GetStatus(), "촬영 중 · 이미지 저장: " + CAPTURE_FOLDER);
    EXPECT_EQ(GetButtons(m_viewModel), "stop");
    EXPECT_TRUE(m_viewModel.IsLightOn());

    m_viewModel.Stop();
    images[0].Open();
    FinishJobs();
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetStatus(), CAPTURE_STOPPED);
    EXPECT_EQ(GetButtons(m_viewModel), "mode live camera start settings save");
    EXPECT_FALSE(m_viewModel.IsLightOn());
    EXPECT_FALSE(m_notice.IsVisible());
}

TEST_F(CInspectorViewModelCaptureTest, shouldShowEachImageUntilAPersonSelectsOne)
{
    m_cameras.Select(1);
    std::vector<CGate> images(4);
    HoldImages(images);
    m_viewModel.Start();
    ASSERT_TRUE(m_viewModel.IsInspecting());

    images[0].Open();
    WaitForImage(images[1]);
    EXPECT_EQ(GetCaption(), "12MP_2 · SERIAL2-1.bmp · 03:04:59");
    EXPECT_EQ(GetSummary(), "찍은 이미지 1장 · 판정 안 함 1");
    images[1].Open();
    WaitForImage(images[2]);
    EXPECT_EQ(GetCaption(), "12MP_2 · SERIAL2-2.bmp · 03:04:59");
    EXPECT_EQ(GetSummary(), "찍은 이미지 2장 · 판정 안 함 2");

    m_selection.Select(0);
    images[2].Open();
    WaitForImage(images[3]);
    m_viewModel.Stop();
    images[3].Open();
    FinishJobs();
    // The image that was being captured at the stop is there too.
    EXPECT_EQ(GetSummary(), "찍은 이미지 4장 · 판정 안 함 4");
    EXPECT_EQ(m_selection.GetIndex(), 0);
}

TEST_F(CInspectorViewModelCaptureTest, shouldKeepTellingAboutTheCaptureDuringASearch)
{
    std::vector<CGate> gates(1);
    HoldImages(gates);
    m_viewModel.Start();
    WaitForImage(gates[0]);

    m_cameras.Find();
    EXPECT_EQ(GetStatus(), "촬영 중 · 이미지 저장: " + CAPTURE_FOLDER);
    WaitForJobs(m_searchThread);
    QCoreApplication::processEvents();

    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_EQ(GetStatus(), "촬영 중 · 이미지 저장: " + CAPTURE_FOLDER);
    EXPECT_EQ(m_cameras.GetSelected(), CAMERA_1);
    m_viewModel.Stop();
    gates[0].Open();
    FinishJobs();
    EXPECT_EQ(GetStatus(), CAPTURE_STOPPED);
}

TEST_F(CInspectorViewModelCaptureTest, shouldTellThatThereIsNoCameraOnlyWhenItDoesNotCapture)
{
    std::vector<CGate> gates(1);
    HoldImages(gates);
    m_viewModel.Start();
    WaitForImage(gates[0]);
    m_cameraGateway.SetFindResult({});

    m_cameras.Find();
    WaitForJobs(m_searchThread);
    QCoreApplication::processEvents();
    EXPECT_FALSE(m_cameras.IsSearching());
    EXPECT_FALSE(m_notice.IsVisible());

    m_viewModel.Stop();
    gates[0].Open();
    FinishJobs();
    EXPECT_FALSE(m_notice.IsVisible());
    m_cameras.Find();
    FinishJobs();
    EXPECT_EQ(GetNotice(), CAMERA_NOT_FOUND);
}

TEST_F(CInspectorViewModelCaptureTest, shouldHearAStopRightAfterTheStart)
{
    Capture({"1.bmp"});
    CGate gate;
    m_jobThread.Post([&gate](std::stop_token) { gate.Pass(); }, [] {});

    m_viewModel.Start();
    EXPECT_TRUE(m_viewModel.IsInspecting());
    m_viewModel.Stop();
    gate.Open();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetStatus(), "멈췄습니다.");
    EXPECT_THAT(m_cameraCalls, ElementsAre(HasSubstr("Find")));
    EXPECT_EQ(GetProgress(), "찍은 이미지 1장");
}

TEST_F(CInspectorViewModelCaptureTest, shouldTellWhyItEndedAndStartAgainWithTheButtonOfTheNotice)
{
    CaptureUntilNoneArrives(2);
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(GetNotice(), "카메라에서 이미지가 오지 않았습니다. 5초 동안 기다린 뒤 검사를 멈췄습니다. 그때까지 찍은 이미지 2장은 남아 있습니다.");
    EXPECT_EQ(GetStatus(), CAPTURE_STOPPED);
    EXPECT_EQ(GetProgress(), "찍은 이미지 2장");
    EXPECT_FALSE(m_viewModel.IsLightOn());

    m_cameraGateway.SetConnectResult(std::unexpected{NO_ANSWER});
    m_notice.InvokeAction();
    EXPECT_TRUE(m_viewModel.IsInspecting());
    FinishJobs();
    EXPECT_EQ(GetNotice(), "카메라 2MP_1에 연결하지 못했습니다. 다른 프로그램이 쓰고 있지 않은지 확인해 주세요.");
    // This capture has no folder.
    EXPECT_EQ(GetStatus(), "멈췄습니다.");
    EXPECT_EQ(GetProgress(), "찍은 이미지 2장");

    m_cameraGateway.SetConnectResult({});
    m_viewModel.Start();
    EXPECT_FALSE(m_notice.IsVisible());
    FinishJobs();
    EXPECT_EQ(GetStatus(), "멈췄습니다. 이미지 저장: /captures/2026-01-02_03-04-59-2/2MP_1");
}

TEST_F(CInspectorViewModelCaptureTest, shouldShowThatTheLightCouldNotBeTurnedOff)
{
    m_light.SetTurnOffResult(std::unexpected{"no answer"});
    CaptureUntilNoneArrives(2);
    EXPECT_EQ(GetNotice(), "조명이 응답하지 않아 검사를 멈췄습니다.");
    EXPECT_TRUE(m_viewModel.IsLightOn());

    m_light.SetTurnOffResult({});
    CaptureUntilNoneArrives(2);
    EXPECT_FALSE(m_viewModel.IsLightOn());
}

TEST_F(CInspectorViewModelCaptureTest, shouldRememberTheCameraBeforeItConnects)
{
    // The search selected it, which is no reason to save it.
    EXPECT_EQ(m_settingsRepository.GetSaves().back().cameraSerial, std::nullopt);
    std::optional<std::string> savedSerialNumber;
    m_cameraGateway.SetOnConnect([this, &savedSerialNumber](const std::stop_token&) { savedSerialNumber = m_settingsRepository.GetSaves().back().cameraSerial; });

    CaptureUntilNoneArrives(1);
    EXPECT_EQ(savedSerialNumber, CAMERA_1.sSerialNumber);

    // The next search selects it too, although another camera comes first now.
    m_cameraGateway.SetFindResult({{{.sSerialNumber = "SERIAL3", .sModelName = "MODEL-1", .sTableName = "1MP_1"}, CAMERA_1}});
    m_cameras.Find();
    FinishJobs();
    EXPECT_EQ(m_cameras.GetSelected(), CAMERA_1);
}

TEST_F(CInspectorViewModelCaptureTest, shouldAskAndThenFinishTheImageBeforeItQuits)
{
    int iReadyCount = 0;
    QObject::connect(&m_viewModel, &CInspectorViewModel::ReadyToQuit, [&iReadyCount] { ++iReadyCount; });
    std::vector<CGate> images(2);
    HoldImages(images);
    m_viewModel.Start();
    ASSERT_TRUE(m_viewModel.IsInspecting());

    EXPECT_FALSE(m_viewModel.RequestClose());
    EXPECT_TRUE(m_viewModel.IsQuitPromptVisible());
    images[0].Open();
    WaitForImage(images[1]);
    m_viewModel.ConfirmQuit();
    QCoreApplication::processEvents();
    EXPECT_EQ(iReadyCount, 0);
    images[1].Open();
    FinishJobs();

    EXPECT_EQ(iReadyCount, 1);
    EXPECT_EQ(GetProgress(), "찍은 이미지 2장");
}

TEST_F(CInspectorViewModelCaptureTest, shouldKeepTheImagesAfterAnUnexpectedError)
{
    m_cameraGateway.SetAnswers({.onWait = [](size_t number) {
        if (number == 3)
        {
            throw std::runtime_error{"broken"};
        }

        return MakeCapturedImage();
    }});

    m_viewModel.Start();
    FinishJobs();

    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_FALSE(m_viewModel.IsLightOn());
    EXPECT_EQ(GetNotice(), UNEXPECTED_ERROR);
    EXPECT_EQ(GetStatus(), CAPTURE_STOPPED);
    EXPECT_THAT(::GetResults(m_liveList.GetItems()), ElementsAre(NO_REFERENCE, NO_REFERENCE));
}

/**
 * @brief The program with somebody who waits for its end.
 */
class CInspectorViewModelQuitTest : public CInspectorViewModelTest
{
protected:
    CInspectorViewModelQuitTest()
    {
        QObject::connect(&m_viewModel, &CInspectorViewModel::ReadyToQuit, [this] {
            // The window asks again when the program ends, and must not be held back then.
            EXPECT_TRUE(m_viewModel.RequestClose());
            ++m_iReadyCount;
        });
    }

    int m_iReadyCount = 0;
};

TEST_F(CInspectorViewModelQuitTest, shouldCloseAtOnceWhenNothingRuns)
{
    StartUpWithImages({"1.png"});
    InspectAll();

    EXPECT_TRUE(m_viewModel.RequestClose());

    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    EXPECT_EQ(m_iReadyCount, 0);
}

TEST_F(CInspectorViewModelQuitTest, shouldGoOnInspectingWhileItAsksAndWhenThePersonStays)
{
    StartUpWithImages({"1.png", "2.png"});
    CGate gate;
    HoldAt("1.png", gate);

    m_viewModel.Start();
    gate.WaitForJob();
    EXPECT_FALSE(m_viewModel.RequestClose());
    EXPECT_TRUE(m_viewModel.IsQuitPromptVisible());
    gate.Open();
    WaitForJobs(m_jobThread);
    m_viewModel.KeepRunning();
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    QCoreApplication::processEvents();

    EXPECT_THAT(GetResults(), Each(NO_REFERENCE));
    EXPECT_EQ(GetStatus(), "검사를 마쳤습니다.");
    EXPECT_EQ(m_iReadyCount, 0);
}

TEST_F(CInspectorViewModelQuitTest, shouldFinishTheImageBeforeItQuits)
{
    StartUpWithImages({"1.png", "2.png", "3.png"});
    CGate gate;
    HoldAt("2.png", gate);

    m_viewModel.Start();
    gate.WaitForJob();
    EXPECT_FALSE(m_viewModel.RequestClose());
    m_viewModel.ConfirmQuit();
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    // Somebody who already answered is not asked again.
    EXPECT_FALSE(m_viewModel.RequestClose());
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    QCoreApplication::processEvents();
    EXPECT_EQ(m_iReadyCount, 0);
    gate.Open();
    FinishJobs();

    EXPECT_EQ(m_iReadyCount, 1);
    EXPECT_THAT(GetResults(), ElementsAre(NO_REFERENCE, NO_REFERENCE, std::nullopt));
}

TEST_F(CInspectorViewModelQuitTest, shouldQuitAtOnceWhenTheInspectionEndedWhileItAsked)
{
    StartUpWithImages({"1.png"});
    m_viewModel.Start();
    EXPECT_FALSE(m_viewModel.RequestClose());
    FinishJobs();
    EXPECT_TRUE(m_viewModel.IsQuitPromptVisible());
    EXPECT_EQ(m_iReadyCount, 0);

    m_viewModel.ConfirmQuit();

    EXPECT_EQ(m_iReadyCount, 1);
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
}

TEST_F(CInspectorViewModelQuitTest, shouldQuitEvenWhenTheInspectionFailsMeanwhile)
{
    StartUpWithImages({"1.png"});
    CGate gate;
    m_reader.SetOnRead([&gate](const std::filesystem::path&) {
        gate.Pass();
        throw std::runtime_error{"broken"};
    });

    m_viewModel.Start();
    gate.WaitForJob();
    EXPECT_FALSE(m_viewModel.RequestClose());
    m_viewModel.ConfirmQuit();
    gate.Open();
    FinishJobs();

    EXPECT_EQ(m_iReadyCount, 1);
}

TEST_F(CInspectorViewModelQuitTest, shouldCancelAReferenceWithoutAskingAndThenQuit)
{
    StartUpWithImages({"1.png", "2.png"}, true);
    InspectAll();
    CGate gate;
    HoldAt("1.png", gate);

    m_reference.Create(QStringLiteral("너트"), GetUrl(FOLDER));
    gate.WaitForJob();
    EXPECT_FALSE(m_viewModel.RequestClose());
    EXPECT_FALSE(m_viewModel.IsQuitPromptVisible());
    // Nothing new begins while the program ends.
    m_viewModel.Start();
    m_viewModel.Reinspect();
    EXPECT_FALSE(m_viewModel.IsInspecting());
    EXPECT_EQ(m_iReadyCount, 0);
    gate.Open();
    FinishJobs();

    EXPECT_EQ(m_iReadyCount, 1);
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FOLDER / "1.png", FOLDER / "2.png", FOLDER / "1.png"));
    EXPECT_THAT(m_referenceRepository.GetSaves(), IsEmpty());
}

TEST_F(CInspectorViewModelQuitTest, shouldWaitForAnInspectionBehindAReference)
{
    StartUpWithImages({"1.png", "2.png"});
    CGate gate;
    HoldAt("1.png", gate);

    m_reference.Create(QStringLiteral("너트"), GetUrl(FOLDER));
    m_viewModel.Start();
    gate.WaitForJob();
    EXPECT_FALSE(m_viewModel.RequestClose());
    EXPECT_TRUE(m_viewModel.IsQuitPromptVisible());
    m_viewModel.ConfirmQuit();
    gate.Open();
    FinishJobs();

    EXPECT_EQ(m_iReadyCount, 1);
    // The reference read one image, and the inspection none.
    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(1));
}

TEST_F(CInspectorViewModelQuitTest, shouldWaitForAReferenceBehindAnInspection)
{
    StartUpWithImages({"1.png"});

    m_viewModel.Start();
    m_reference.Create(QStringLiteral("너트"), GetUrl(FOLDER));
    EXPECT_FALSE(m_viewModel.RequestClose());
    m_viewModel.ConfirmQuit();
    FinishJobs();

    EXPECT_EQ(m_iReadyCount, 1);
    EXPECT_FALSE(m_reference.IsCreating());
}

// QML

TEST_F(CInspectorViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property InspectorViewModel inspector
        property list<string> requests: []
        readonly property string mode: [inspector.liveMode, inspector.cameraSdkAvailable].join(" ")
        readonly property string buttons: [
            inspector.canChangeMode, inspector.canEnterLive, inspector.canSelectFolder, inspector.canSelectCamera, inspector.canStart,
            inspector.canStop, inspector.canChangeSettings, inspector.canReinspect, inspector.canSaveResults
        ].map(can => can ? "1" : "0").join("")
        readonly property bool inspecting: inspector.inspecting
        readonly property string datasetFolder: inspector.datasetFolder
        readonly property int sensitivity: inspector.sensitivity
        readonly property InspectionListModel list: inspector.list
        readonly property string summary: inspector.summaryText
        readonly property string rates: [inspector.caughtRateText, inspector.falseAlarmRateText, inspector.ratesNoteText].join(" | ")
        readonly property string status: inspector.statusText
        readonly property string progress: inspector.progressText
        readonly property bool asking: inspector.quitPromptVisible
        Component.onCompleted: {
            // The signals begin with a capital letter, so QML finds no handler such as `onReadyToQuit` for them.
            inspector.FolderDialogRequested.connect(() => requests.push("folder"))
            inspector.ReferenceDialogRequested.connect(() => requests.push("reference"))
            inspector.ReadyToQuit.connect(() => requests.push("quit"))
        }
        function selectFolder(folder: url) { inspector.SelectFolder(folder) }
        function start() { inspector.Start() }
        function stopAndSave() { inspector.Stop(); inspector.Reinspect(); inspector.SaveResults() }
        function setSensitivity(level: int) { inspector.SetSensitivity(level) }
        function askToClose(): bool { return inspector.RequestClose() }
        function stay() { inspector.KeepRunning() }
        function quit() { inspector.ConfirmQuit() }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"inspector", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto getText = [&pObject](const char* pszName) { return pObject->property(pszName).toString().toStdString(); };
    AddImages(FOLDER, {"good/1.png"});
    EXPECT_EQ(getText("mode"), "false false");
    EXPECT_EQ(getText("buttons"), "101000100");
    EXPECT_EQ(pObject->property("list").value<CInspectionListModel*>(), &m_list);

    QMetaObject::invokeMethod(pObject.get(), "selectFolder", GetUrl(FOLDER));
    QMetaObject::invokeMethod(pObject.get(), "setSensitivity", 6);
    FinishJobs();
    EXPECT_EQ(getText("buttons"), "101010100");
    EXPECT_EQ(getText("datasetFolder"), "/images/nuts");
    EXPECT_EQ(getText("sensitivity"), "6");
    EXPECT_EQ(getText("status"), "이미지 1장을 찾았습니다.");
    EXPECT_EQ(getText("progress"), "0 / 1");

    QMetaObject::invokeMethod(pObject.get(), "start");
    EXPECT_EQ(getText("inspecting"), "true");
    EXPECT_EQ(getText("buttons"), "000001000");
    bool bClose = true;
    QMetaObject::invokeMethod(pObject.get(), "askToClose", qReturnArg(bClose));
    EXPECT_FALSE(bClose);
    EXPECT_EQ(getText("asking"), "true");
    QMetaObject::invokeMethod(pObject.get(), "stay");
    EXPECT_EQ(getText("asking"), "false");
    FinishJobs();
    EXPECT_EQ(getText("inspecting"), "false");
    EXPECT_EQ(getText("buttons"), "101010101");
    EXPECT_EQ(getText("summary"), "이미지 1장 · 검사함 1장 · 판정 안 함 1");
    EXPECT_EQ(getText("rates"), " |  | 검사 기준이 없어 비율을 계산하지 않습니다");

    QMetaObject::invokeMethod(pObject.get(), "stopAndSave");
    FinishJobs();
    EXPECT_EQ(getText("status"), "결과를 저장했습니다: /results/results.csv");
    m_notice.Show(FolderHasNoImages{});
    m_notice.InvokeAction();
    m_notice.Show(ReferenceUnreadable{.mode = Mode::Dataset});
    m_notice.InvokeAction();
    QMetaObject::invokeMethod(pObject.get(), "quit");
    EXPECT_EQ(pObject->property("requests").toStringList().join(" ").toStdString(), "folder reference quit");
}

TEST_F(CInspectorViewModelLiveTest, shouldLetQmlFollowTheMode)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property InspectorViewModel inspector
        readonly property bool live: inspector.liveMode
        readonly property InspectionListModel list: inspector.list
        function setLive(live: bool) { inspector.SetLiveMode(live) }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"inspector", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    EXPECT_FALSE(pObject->property("live").toBool());
    EXPECT_EQ(pObject->property("list").value<CInspectionListModel*>(), &m_list);

    QMetaObject::invokeMethod(pObject.get(), "setLive", true);

    EXPECT_TRUE(pObject->property("live").toBool());
    EXPECT_EQ(pObject->property("list").value<CInspectionListModel*>(), &m_liveList);
}

TEST(InspectorViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "InspectorViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
