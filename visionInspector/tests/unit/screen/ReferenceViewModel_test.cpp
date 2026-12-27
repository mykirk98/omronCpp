#include "ReferenceViewModel.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <latch>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

#include <QByteArray>
#include <QCoreApplication>
#include <QEventLoop>
#include <QMetaObject>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "FakeClock.h"
#include "FakeImageFolder.h"
#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "IImageFolder.h"
#include "IReferenceRepository.h"
#include "JobThread.h"
#include "LocalTime.h"
#include "Mode.h"
#include "NutImage.h"
#include "Reference.h"
#include "ReferenceCreation.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 1, .iDay = 2, .iHour = 3, .iMinute = 4, .iSecond = 59, .iUtcOffsetMinutes = 540};
static const std::filesystem::path FOLDER = "/images/nuts";
static const QString NAME = QStringLiteral("금속 너트");
static const std::string UNEXPECTED_ERROR = "예상하지 못한 오류로 검사 기준을 만들지 못했습니다. 자세한 내용은 로그 파일에 있습니다: /logs/2026-12-28-01.log";

/** @brief Write a folder the way the window for choosing one gives it. */
static QUrl GetUrl(const std::filesystem::path& folder)
{
    return QUrl::fromLocalFile(QString::fromStdString(folder.string()));
}

/** @brief Wait until all jobs posted before have ended. What they reported still waits for this thread. */
static void WaitForJobs(CJobThread& jobThread)
{
    const std::shared_ptr<std::latch> pEnded = std::make_shared<std::latch>(1);
    jobThread.Post([pEnded](std::stop_token) { pEnded->count_down(); }, [] {});
    pEnded->wait();
}

/** @brief Write what the window shows of the progress, such as `3 / 4`, and whether only the calculation is left. */
static std::string GetProgress(const CReferenceViewModel& viewModel)
{
    return std::format("{} / {}{}", viewModel.GetProgressDone(), viewModel.GetProgressTotal(), viewModel.IsComputing() ? " computing" : "");
}

/** @brief Write what the screen shows about the reference of the mode it is in. */
static std::string GetReference(const CReferenceViewModel& viewModel)
{
    return std::format("{} | {} | {}", viewModel.Exists(), viewModel.GetName().toStdString(), viewModel.GetDetailText().toStdString());
}

/** @brief Make a QML component that knows the types of the program. */
static std::unique_ptr<QQmlComponent> MakeComponent(QQmlEngine& engine, const std::string& sBody)
{
    std::unique_ptr<QQmlComponent> pComponent = std::make_unique<QQmlComponent>(&engine);
    pComponent->setData(QByteArray::fromStdString("import QtQml\nimport VisionInspector\n" + sBody), QUrl{});
    return pComponent;
}

/**
 * @brief A folder that is so large that its listing only ends with a stop.
 */
class CEndlessImageFolder final : public IImageFolder
{
public:
    [[nodiscard]] std::expected<std::vector<std::filesystem::path>, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const override
    {
        std::mutex mutex;
        std::unique_lock lock{mutex};
        std::condition_variable_any stopped;
        stopped.wait_for(lock, stopToken, std::chrono::seconds{10}, [] { return false; });
        EXPECT_TRUE(stopToken.stop_requested()) << "nobody stopped the listing of " << folder;
        return std::unexpected{ListFailure::Stopped};
    }
};

/**
 * @brief A disk that is so slow that somebody can cancel while it saves.
 */
class CSlowReferenceRepository final : public IReferenceRepository
{
public:
    /** @brief Wait until a reference is being saved. */
    void WaitForSave()
    {
        m_saving.wait();
    }

    /** @brief Let the saving end, which works. */
    void EndSave()
    {
        m_saved.count_down();
    }

    [[nodiscard]] std::expected<std::optional<CReference>, std::string> Load(Mode) const override
    {
        return std::nullopt;
    }

    [[nodiscard]] std::expected<void, std::string> Save(Mode, const CReference&) override
    {
        m_saving.count_down();
        m_saved.wait();
        return {};
    }

private:
    std::latch m_saving{1};
    std::latch m_saved{1};
};

/** @brief A program that has no reference yet, and the window for making one. */
class CReferenceViewModelTest : public testing::Test
{
protected:
    void TearDown() override
    {
        // The jobs use the view model, so they end first, as in the program.
        m_jobThread.Shutdown();
    }

    /** @brief Fill a folder with images that are numbered from 1 and cannot be read yet. */
    void AddFiles(const std::filesystem::path& folder, size_t count)
    {
        std::vector<std::filesystem::path> files;
        for (size_t number = 1; number <= count; ++number)
        {
            files.emplace_back(std::format("{}.png", number));
        }
        m_lister.SetFiles(folder, files);
    }

    /** @brief Fill `FOLDER` with images of nuts that are numbered from 1. */
    void AddNuts(size_t count)
    {
        AddFiles(FOLDER, count);
        const cv::Mat nut = DrawNutImage({.scale = 0.9});
        for (size_t number = 1; number <= count; ++number)
        {
            m_reader.SetImage(FOLDER / std::format("{}.png", number), nut);
        }
    }

    /** @brief Wait until all jobs have ended and the view model knows what they reported. */
    void FinishJobs()
    {
        WaitForJobs(m_jobThread);
        QCoreApplication::processEvents();
    }

    /** @brief Make a reference from `FOLDER` and wait until that worked or failed. */
    void CreateAndFinish()
    {
        m_viewModel.Create(NAME, GetUrl(FOLDER));
        FinishJobs();
        EXPECT_FALSE(m_viewModel.IsCreating());
    }

    CFakeImageFolder m_lister;
    CFakeImageReader m_reader;
    CFakeReferenceRepository m_repository;
    CFakeLogger m_logger;
    CReferenceShelf m_references{m_repository, m_logger};
    const CFakeClock m_clock{NOW};
    CReferenceCreation m_creation{m_lister, m_reader, m_references, m_clock, m_logger};
    CJobThread m_jobThread{m_logger};
    CReferenceViewModel m_viewModel{m_jobThread, m_creation, "/logs/2026-12-28-01.log"};
};

TEST_F(CReferenceViewModelTest, shouldShowTheReferenceOfTheModeOnTheScreen)
{
    std::vector<std::string> changes;
    QObject::connect(&m_viewModel, &CReferenceViewModel::InfoChanged, [this, &changes] { changes.push_back(GetReference(m_viewModel)); });
    EXPECT_EQ(GetReference(m_viewModel), "false |  | ");

    m_viewModel.SetInfo(Mode::Dataset, ReferenceInfo{.sName = "금속 너트", .iImageCount = 220, .createdAt = {.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 12, .iMinute = 40, .iSecond = 31}});
    // The mode that is not on the screen changes nothing there.
    m_viewModel.SetInfo(Mode::Live, ReferenceInfo{.sName = "금속 너트 (카메라)", .iImageCount = 1040, .createdAt = NOW});
    m_viewModel.SetMode(Mode::Dataset);
    m_viewModel.SetMode(Mode::Live);
    m_viewModel.SetInfo(Mode::Live, std::nullopt);

    EXPECT_THAT(changes, ElementsAre("true | 금속 너트 | 정상 이미지 220장 · 2026-12-27 12:40",
                                     "true | 금속 너트 (카메라) | 정상 이미지 1040장 · 2026-01-02 03:04",
                                     "false |  | "));
    EXPECT_TRUE(m_viewModel.Has(Mode::Dataset));
    EXPECT_FALSE(m_viewModel.Has(Mode::Live));
}

TEST_F(CReferenceViewModelTest, shouldShowHowManyImagesTheFolderHas)
{
    std::vector<std::string> texts;
    QObject::connect(&m_viewModel, &CReferenceViewModel::FoundTextChanged, [this, &texts] { texts.push_back(m_viewModel.GetFoundText().toStdString()); });
    const auto count = [this](const std::filesystem::path& folder) {
        m_viewModel.CountImages(GetUrl(folder));
        FinishJobs();
    };
    AddFiles("/images/220", 220);
    AddFiles("/images/300", 300);
    AddFiles("/images/301", 301);

    count("/images/220");
    count("/images/300");
    count("/images/301");
    count("/missing");

    // The number of the folder before is gone as soon as another one is chosen.
    EXPECT_THAT(texts, ElementsAre("정상 이미지 220장을 찾았습니다.", "",
                                   "정상 이미지 300장을 찾았습니다.", "",
                                   "정상 이미지 301장을 찾았습니다. 그 가운데 300장을 고르게 골라 씁니다.", "",
                                   "정상 이미지 0장을 찾았습니다."));
}

TEST_F(CReferenceViewModelTest, shouldKeepEveryCharacterOfTheFolder)
{
    const std::filesystem::path folder = "/images/금속 너트 #1 (50%25)?";
    AddFiles(folder, 3);

    m_viewModel.CountImages(GetUrl(folder));
    m_viewModel.Create(NAME, GetUrl(folder));
    FinishJobs();

    EXPECT_THAT(m_lister.GetListedFolders(), ElementsAre(folder, folder));
    EXPECT_EQ(m_viewModel.GetFoundText().toStdString(), "정상 이미지 3장을 찾았습니다.");
}

TEST_F(CReferenceViewModelTest, shouldNotShowTheNumberOfAFolderThatIsNoLongerChosen)
{
    std::vector<std::string> texts;
    QObject::connect(&m_viewModel, &CReferenceViewModel::FoundTextChanged, [this, &texts] { texts.push_back(m_viewModel.GetFoundText().toStdString()); });
    AddFiles("/images/old", 1);
    AddFiles("/images/new", 2);

    m_viewModel.CountImages(GetUrl("/images/old"));
    // The number is known, but the view model did not get to it yet.
    WaitForJobs(m_jobThread);
    m_viewModel.CountImages(GetUrl("/images/new"));
    FinishJobs();

    EXPECT_THAT(texts, ElementsAre("정상 이미지 2장을 찾았습니다."));
}

TEST_F(CReferenceViewModelTest, shouldStopTheCountingThatNobodyWaitsFor)
{
    const CEndlessImageFolder lister;
    CReferenceCreation creation{lister, m_reader, m_references, m_clock, m_logger};
    CReferenceViewModel viewModel{m_jobThread, creation, {}};

    viewModel.CountImages(GetUrl("/images/old"));
    viewModel.CountImages(GetUrl("/images/new"));
    viewModel.Cancel();
    FinishJobs();

    EXPECT_EQ(viewModel.GetFoundText().toStdString(), "");
}

TEST_F(CReferenceViewModelTest, shouldShowHowManyImagesWereHandledAndThenThatItCalculates)
{
    std::vector<std::string> steps;
    const auto record = [this, &steps] { steps.push_back((m_viewModel.IsCreating() ? "creating " : "ended ") + GetProgress(m_viewModel)); };
    AddFiles(FOLDER, 4);
    QObject::connect(&m_viewModel, &CReferenceViewModel::CreatingChanged, record);
    QObject::connect(&m_viewModel, &CReferenceViewModel::ProgressChanged, record);

    m_viewModel.Create(NAME, GetUrl(FOLDER));
    // It is creating even before the job had its turn, and nothing changes before this thread gets to it.
    WaitForJobs(m_jobThread);
    EXPECT_THAT(steps, ElementsAre("creating 0 / 0"));

    QCoreApplication::processEvents();
    EXPECT_THAT(steps, ElementsAre("creating 0 / 0",
                                   "creating 0 / 4", "creating 1 / 4", "creating 2 / 4", "creating 3 / 4", "creating 4 / 4 computing",
                                   "ended 0 / 0", "ended 0 / 0"));
}

TEST_F(CReferenceViewModelTest, shouldShowTheProgressWhileItReads)
{
    AddFiles(FOLDER, 4);
    std::latch progressShown{1};
    m_reader.SetOnRead([this, &progressShown](const std::filesystem::path&) {
        if (m_reader.GetReadFiles().size() == 3)
        {
            progressShown.wait();
        }
    });

    m_viewModel.Create(NAME, GetUrl(FOLDER));
    while (m_viewModel.GetProgressDone() < 1)
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    EXPECT_TRUE(m_viewModel.IsCreating());
    EXPECT_EQ(GetProgress(m_viewModel), "1 / 4");
    progressShown.count_down();
    FinishJobs();
    EXPECT_FALSE(m_viewModel.IsCreating());
}

TEST_F(CReferenceViewModelTest, shouldShowTheNewReferenceInTheModeItWasMadeForAndTellHowManyImagesWereLeftOut)
{
    std::vector<std::string> statuses;
    QObject::connect(&m_viewModel, &CReferenceViewModel::Created, [this, &statuses](const QString& status) {
        EXPECT_FALSE(m_viewModel.IsCreating());
        EXPECT_TRUE(m_viewModel.Has(Mode::Live));
        statuses.push_back(status.toStdString());
    });
    AddNuts(23);
    m_reader.RemoveImage(FOLDER / "1.png");
    m_reader.RemoveImage(FOLDER / "7.png");
    m_viewModel.CountImages(GetUrl(FOLDER));

    m_viewModel.SetMode(Mode::Live);
    // Text that looks like a place to fill in stays as it is.
    m_viewModel.Create(QStringLiteral("너트 %2 %1"), GetUrl(FOLDER));
    m_viewModel.SetMode(Mode::Dataset);
    FinishJobs();

    EXPECT_THAT(statuses, ElementsAre("검사 기준을 만들었습니다: 너트 %2 %1 (정상 이미지 21장). 읽지 못했거나 부품을 찾지 못한 2장은 뺐습니다."));
    EXPECT_EQ(GetReference(m_viewModel), "false |  | ");
    m_viewModel.SetMode(Mode::Live);
    EXPECT_EQ(GetReference(m_viewModel), "true | 너트 %2 %1 | 정상 이미지 21장 · 2026-01-02 03:04");
    EXPECT_TRUE(m_references.GetInfo(Mode::Live).has_value());
    // The window has nothing left to show when it is opened again.
    EXPECT_EQ(m_viewModel.GetFoundText().toStdString(), "");
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "");
}

TEST_F(CReferenceViewModelTest, shouldShowTheNewReferenceWhenTheCancelCameWhileItWasSaved)
{
    CSlowReferenceRepository repository;
    CReferenceShelf references{repository, m_logger};
    CReferenceCreation creation{m_lister, m_reader, references, m_clock, m_logger};
    CReferenceViewModel viewModel{m_jobThread, creation, {}};
    std::vector<std::string> statuses;
    QObject::connect(&viewModel, &CReferenceViewModel::Created, [&statuses](const QString& status) { statuses.push_back(status.toStdString()); });
    viewModel.SetInfo(Mode::Dataset, ReferenceInfo{.sName = "old", .iImageCount = 40, .createdAt = {}});
    AddNuts(20);
    AddFiles("/images/other", 5);

    viewModel.Create(NAME, GetUrl(FOLDER));
    repository.WaitForSave();
    viewModel.Cancel();
    // The window is opened again before the job has ended.
    viewModel.CountImages(GetUrl("/images/other"));
    repository.EndSave();
    FinishJobs();

    EXPECT_THAT(statuses, ElementsAre("검사 기준을 만들었습니다: 금속 너트 (정상 이미지 20장)."));
    EXPECT_EQ(GetReference(viewModel), "true | 금속 너트 | 정상 이미지 20장 · 2026-01-02 03:04");
    EXPECT_FALSE(viewModel.IsCreating());
    EXPECT_EQ(viewModel.GetErrorText().toStdString(), "");
    EXPECT_EQ(viewModel.GetFoundText().toStdString(), "정상 이미지 5장을 찾았습니다.");
}

TEST_F(CReferenceViewModelTest, shouldStopWithinASecondAfterCancelWithoutMovingTheBar)
{
    AddFiles(FOLDER, 300);
    std::latch barMoved{1};
    std::latch cancelled{1};
    m_reader.SetOnRead([this, &barMoved, &cancelled](const std::filesystem::path&) {
        if (m_reader.GetReadFiles().size() == 11)
        {
            barMoved.count_down();
            cancelled.wait();
        }
    });
    m_viewModel.Create(NAME, GetUrl(FOLDER));
    // Ten images were handled, but the view model did not get to that yet.
    barMoved.wait();
    std::vector<std::string> steps;
    const auto record = [this, &steps] { steps.push_back((m_viewModel.IsCreating() ? "creating " : "ended ") + GetProgress(m_viewModel)); };
    QObject::connect(&m_viewModel, &CReferenceViewModel::ProgressChanged, record);
    QObject::connect(&m_viewModel, &CReferenceViewModel::CreatingChanged, record);

    m_viewModel.Cancel();
    const auto cancelledAt = std::chrono::steady_clock::now();
    cancelled.count_down();
    // The old reference is safe only when the job has ended, so it still counts as creating.
    EXPECT_TRUE(m_viewModel.IsCreating());
    while (m_viewModel.IsCreating())
    {
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    }

    EXPECT_LT(std::chrono::steady_clock::now() - cancelledAt, std::chrono::seconds{1});
    EXPECT_THAT(steps, ElementsAre("ended 0 / 0"));
    EXPECT_EQ(m_reader.GetReadFiles().size(), 11U);
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "");
    EXPECT_FALSE(m_viewModel.Exists());
}

TEST_F(CReferenceViewModelTest, shouldCancelWhileTheImagesAreStillCounted)
{
    const CEndlessImageFolder lister;
    CReferenceCreation creation{lister, m_reader, m_references, m_clock, m_logger};
    CReferenceViewModel viewModel{m_jobThread, creation, {}};

    viewModel.CountImages(GetUrl(FOLDER));
    viewModel.Create(NAME, GetUrl(FOLDER));
    viewModel.Cancel();
    FinishJobs();

    EXPECT_FALSE(viewModel.IsCreating());
    EXPECT_EQ(viewModel.GetErrorText().toStdString(), "");
}

TEST_F(CReferenceViewModelTest, shouldShowEveryProblemAsTheSpecificationSays)
{
    AddNuts(3);
    CreateAndFinish();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 3장입니다.");

    m_reader.SetImage(FOLDER / "2.png", cv::Mat{500, 700, CV_8UC3, cv::Scalar::all(20)});
    CreateAndFinish();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "이미지의 크기가 모두 같아야 합니다. 크기가 다른 이미지: /images/nuts/2.png");

    AddNuts(20);
    m_repository.SetSaveResult(std::unexpected{"disk full"});
    CreateAndFinish();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "검사 기준을 저장하지 못했습니다. 디스크의 남은 공간을 확인해 주세요.");

    m_reader.SetOnRead([](const std::filesystem::path&) { throw std::runtime_error{"broken"}; });
    CreateAndFinish();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), UNEXPECTED_ERROR);
    EXPECT_THAT(m_logger.GetLines().back(), "[error] unexpected_error cause=broken");
    EXPECT_FALSE(m_viewModel.Exists());
}

TEST_F(CReferenceViewModelTest, shouldShowTheProblemBeforeItNoLongerCreates)
{
    std::vector<std::string> steps;
    QObject::connect(&m_viewModel, &CReferenceViewModel::CreatingChanged, [this, &steps] { steps.push_back((m_viewModel.IsCreating() ? "creating: " : "ended: ") + m_viewModel.GetErrorText().toStdString()); });
    AddFiles(FOLDER, 0);

    CreateAndFinish();
    // The problem of the first try is gone while the second one runs.
    m_lister.SetOnList([] { throw std::runtime_error{"broken"}; });
    CreateAndFinish();

    EXPECT_THAT(steps, ElementsAre("creating: ", "ended: 정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 0장입니다.",
                                   "creating: ", "ended: " + UNEXPECTED_ERROR));
}

TEST_F(CReferenceViewModelTest, shouldForgetTheProblemWithAnotherFolderOrACancel)
{
    std::vector<std::string> texts;
    QObject::connect(&m_viewModel, &CReferenceViewModel::ErrorTextChanged, [this, &texts] { texts.push_back(m_viewModel.GetErrorText().toStdString()); });
    AddFiles(FOLDER, 0);
    const std::string sProblem = "정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 0장입니다.";

    CreateAndFinish();
    m_viewModel.CountImages(GetUrl("/images/other"));
    EXPECT_THAT(texts, ElementsAre(sProblem, ""));

    CreateAndFinish();
    m_viewModel.Cancel();
    m_viewModel.Cancel();
    EXPECT_THAT(texts, ElementsAre(sProblem, "", sProblem, ""));
    EXPECT_EQ(m_viewModel.GetFoundText().toStdString(), "");
}

TEST_F(CReferenceViewModelTest, shouldNotShowAProblemThatCameJustBeforeTheCancel)
{
    AddFiles(FOLDER, 0);

    m_viewModel.Create(NAME, GetUrl(FOLDER));
    WaitForJobs(m_jobThread);
    m_viewModel.Cancel();
    QCoreApplication::processEvents();

    EXPECT_FALSE(m_viewModel.IsCreating());
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "");
}

TEST_F(CReferenceViewModelTest, shouldShowAnUnexpectedErrorEvenAfterTheCancel)
{
    m_lister.SetOnList([] { throw std::runtime_error{"broken"}; });

    m_viewModel.Create(NAME, GetUrl(FOLDER));
    WaitForJobs(m_jobThread);
    m_viewModel.Cancel();
    QCoreApplication::processEvents();

    EXPECT_FALSE(m_viewModel.IsCreating());
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), UNEXPECTED_ERROR);
}

TEST_F(CReferenceViewModelTest, shouldShowAnUnexpectedErrorOfTheCountingOnlyForTheChosenFolder)
{
    m_lister.SetOnList([this] {
        if (m_lister.GetListedFolders().back() == "/images/broken")
        {
            throw std::runtime_error{"broken"};
        }
    });
    AddFiles("/images/good", 5);

    m_viewModel.CountImages(GetUrl("/images/broken"));
    FinishJobs();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), UNEXPECTED_ERROR);
    EXPECT_EQ(m_viewModel.GetFoundText().toStdString(), "");

    m_viewModel.CountImages(GetUrl("/images/broken"));
    WaitForJobs(m_jobThread);
    m_viewModel.CountImages(GetUrl("/images/good"));
    FinishJobs();
    EXPECT_EQ(m_viewModel.GetErrorText().toStdString(), "");
    EXPECT_EQ(m_viewModel.GetFoundText().toStdString(), "정상 이미지 5장을 찾았습니다.");
}

TEST_F(CReferenceViewModelTest, shouldNotBlameTheCreationForAnUnexpectedErrorOfTheCounting)
{
    std::vector<std::string> texts;
    QObject::connect(&m_viewModel, &CReferenceViewModel::ErrorTextChanged, [this, &texts] { texts.push_back(m_viewModel.GetErrorText().toStdString()); });
    m_lister.SetOnList([this] {
        if (m_lister.GetListedFolders().size() == 1)
        {
            throw std::runtime_error{"broken"};
        }
    });
    AddNuts(20);

    m_viewModel.CountImages(GetUrl(FOLDER));
    m_viewModel.Create(NAME, GetUrl(FOLDER));
    FinishJobs();

    EXPECT_TRUE(m_viewModel.Exists());
    EXPECT_THAT(texts, IsEmpty());
}

TEST_F(CReferenceViewModelTest, shouldNotStartASecondCreationMeanwhile)
{
    AddFiles(FOLDER, 0);

    m_viewModel.Create(NAME, GetUrl(FOLDER));
    m_viewModel.Create(NAME, GetUrl(FOLDER));
    FinishJobs();

    EXPECT_THAT(m_lister.GetListedFolders(), ElementsAre(FOLDER));
}

TEST_F(CReferenceViewModelTest, shouldDropWhatTheJobsReportedWhenItIsDestroyed)
{
    std::vector<std::string> changes;
    std::optional<CReferenceViewModel> viewModel;
    viewModel.emplace(m_jobThread, m_creation, "/logs/2026-12-28-01.log");
    AddFiles(FOLDER, 3);
    viewModel->CountImages(GetUrl(FOLDER));
    viewModel->Create(NAME, GetUrl(FOLDER));
    QObject::connect(&*viewModel, &CReferenceViewModel::CreatingChanged, [&changes] { changes.emplace_back("creating"); });
    QObject::connect(&*viewModel, &CReferenceViewModel::ProgressChanged, [&changes] { changes.emplace_back("progress"); });
    QObject::connect(&*viewModel, &CReferenceViewModel::FoundTextChanged, [&changes] { changes.emplace_back("found"); });

    m_jobThread.Shutdown();
    viewModel.reset();
    QCoreApplication::processEvents();

    EXPECT_THAT(changes, IsEmpty());
}

TEST_F(CReferenceViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    QQmlEngine engine;
    // Each property has its own binding, so each one must tell its changes itself.
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property ReferenceViewModel reference
        property list<string> computed: []
        readonly property bool computing: reference.computing
        readonly property bool exists: reference.exists
        readonly property string name: reference.name
        readonly property string detailText: reference.detailText
        readonly property string foundText: reference.foundText
        readonly property bool creating: reference.creating
        readonly property int progressDone: reference.progressDone
        readonly property int progressTotal: reference.progressTotal
        readonly property string errorText: reference.errorText
        readonly property string shownReference: [exists, name, detailText].join(" | ")
        readonly property string shownWindow: [creating, progressDone, progressTotal, foundText, errorText].join(" | ")
        onComputingChanged: computed.push(computing)
        function count(folder: url) { reference.CountImages(folder) }
        function create(folder: url) { reference.Create("너트", folder) }
        function cancel() { reference.Cancel() }
    })");
    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"reference", QVariant::fromValue(&m_viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto getText = [&pObject](const char* pszName) { return pObject->property(pszName).toString().toStdString(); };
    AddFiles(FOLDER, 2);

    m_viewModel.SetInfo(Mode::Dataset, ReferenceInfo{.sName = "금속 너트", .iImageCount = 220, .createdAt = NOW});
    EXPECT_EQ(getText("shownReference"), "true | 금속 너트 | 정상 이미지 220장 · 2026-01-02 03:04");

    EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "count", GetUrl(FOLDER)));
    FinishJobs();
    EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "create", GetUrl(FOLDER)));
    EXPECT_EQ(getText("shownWindow"), "true | 0 | 0 | 정상 이미지 2장을 찾았습니다. | ");
    FinishJobs();
    EXPECT_EQ(getText("shownWindow"), "false | 0 | 0 | 정상 이미지 2장을 찾았습니다. | 정상 이미지가 20장 이상 필요합니다. 이 폴더에서 쓸 수 있는 이미지는 0장입니다.");
    EXPECT_EQ(pObject->property("computed").toStringList().join(", ").toStdString(), "true, false");

    EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "cancel"));
    EXPECT_EQ(getText("shownWindow"), "false | 0 | 0 |  | ");
}

TEST(ReferenceViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "ReferenceViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
