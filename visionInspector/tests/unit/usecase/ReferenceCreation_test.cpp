#include "ReferenceCreation.h"

#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "FakeClock.h"
#include "FakeImageFolder.h"
#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "IImageFolder.h"
#include "LocalTime.h"
#include "Mode.h"
#include "NutImage.h"
#include "Reference.h"
#include "ReferenceBuilder.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"
#include "SampleReference.h"

using testing::Each;
using testing::ElementsAre;
using testing::ElementsAreArray;
using testing::Field;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::Optional;
using testing::SizeIs;
using testing::VariantWith;

using CreationResult = std::expected<ReferenceCreated, ReferenceCreationFailure>;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};
static constexpr size_t ENOUGH = CReferenceBuilder::MINIMUM_IMAGES;
static const std::filesystem::path FOLDER = "/images/nuts";

/** @brief Name an image so that the order of the numbers is the name order. */
static std::filesystem::path NameFile(size_t number)
{
    return FOLDER / std::format("{}.png", number);
}

/** @brief Name every image from the first number to the last. */
static std::vector<std::filesystem::path> NameFiles(size_t first, size_t last)
{
    std::vector<std::filesystem::path> files;
    for (size_t number = first; number <= last; ++number)
    {
        files.push_back(NameFile(number));
    }
    return files;
}

static cv::Mat DrawSubject(NutSubject subject)
{
    return DrawNutImage({.scale = 0.9, .subject = subject});
}

/** @brief What was known when the code under test told its progress. */
struct Report
{
    size_t done = 0;      ///< Handled images
    size_t total = 0;     ///< All images
    size_t readCount = 0; ///< Reads until then, in both readings
};

/** @brief A program in which both modes have a reference. */
class CReferenceCreationTest : public testing::Test
{
protected:
    CReferenceCreationTest()
    {
        for (const Mode mode : {Mode::Dataset, Mode::Live})
        {
            EXPECT_TRUE(m_references.Replace(mode, MakeSampleReference("old")).has_value());
        }
        m_pOldReference = m_references.Get(Mode::Dataset);
        m_oldSaveCount = m_repository.GetSaves().size();
    }

    /** @brief Fill the folder with images that are numbered from 1 and cannot be read yet, and maybe with folders that cannot be read. */
    void AddFiles(size_t count, const std::vector<SkippedFolder>& skippedFolders = {})
    {
        // Listed backwards, so a list that is not sorted is found out.
        std::vector<std::filesystem::path> files{"notes.txt"};
        for (size_t number = count; number > 0; --number)
        {
            files.push_back(NameFile(number).filename());
        }
        m_lister.SetFiles(FOLDER, files, skippedFolders);
    }

    /** @brief Fill the folder with images of nuts that are numbered from 1, and maybe with folders that cannot be read. */
    void AddNuts(size_t count, const std::vector<SkippedFolder>& skippedFolders = {})
    {
        AddFiles(count, skippedFolders);
        const cv::Mat nut = DrawSubject(NutSubject::Nut);
        for (size_t number = 1; number <= count; ++number)
        {
            m_reader.SetImage(NameFile(number), nut);
        }
    }

    CreationResult Run(std::stop_token stopToken = {}, Mode mode = Mode::Dataset)
    {
        const auto onProgress = [this](size_t done, size_t total) {
            m_reports.push_back({.done = done, .total = total, .readCount = m_reader.GetReadFiles().size()});
            if (m_onReport)
            {
                m_onReport(m_reports.back());
            }
        };
        return m_creation.Run(mode, "너트", FOLDER, onProgress, std::move(stopToken));
    }

    /** @brief Read the progress without the reports that repeat the one before. */
    [[nodiscard]] std::vector<size_t> GetSteps() const
    {
        std::vector<size_t> steps;
        for (const Report& report : m_reports)
        {
            if (steps.empty() || steps.back() != report.done)
            {
                steps.push_back(report.done);
            }
        }
        return steps;
    }

    /** @brief Tell whether every image of the folder was read once before the read that runs now. */
    [[nodiscard]] bool IsSecondReading(size_t imageCount) const
    {
        return m_reader.GetReadFiles().size() > imageCount;
    }

    void ExpectNothingChanged() const
    {
        EXPECT_EQ(m_references.Get(Mode::Dataset), m_pOldReference);
        EXPECT_THAT(m_repository.GetSaves(), SizeIs(m_oldSaveCount));
    }

    CFakeImageFolder m_lister;
    CFakeImageReader m_reader;
    CFakeReferenceRepository m_repository;
    CFakeLogger m_logger;
    CReferenceShelf m_references{m_repository, m_logger};
    const CFakeClock m_clock{NOW};
    CReferenceCreation m_creation{m_lister, m_reader, m_references, m_clock, m_logger};
    std::shared_ptr<const CReference> m_pOldReference;
    size_t m_oldSaveCount = 0;
    std::vector<Report> m_reports;
    std::function<void(const Report& report)> m_onReport;
};

TEST_F(CReferenceCreationTest, shouldCountTheImagesAndHowManyAreUsed)
{
    for (const size_t count : {size_t{0}, size_t{1}, size_t{300}})
    {
        AddFiles(count);
        EXPECT_THAT(m_creation.CountImages(FOLDER, {}), Optional(FieldsAre(count, count)));
    }

    AddFiles(301);
    EXPECT_THAT(m_creation.CountImages(FOLDER, {}), Optional(FieldsAre(301U, 300U)));
    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
}

TEST_F(CReferenceCreationTest, shouldCountNoImageInAFolderThatCannotBeRead)
{
    EXPECT_THAT(m_creation.CountImages("/missing", {}), Optional(FieldsAre(0U, 0U)));
}

TEST_F(CReferenceCreationTest, shouldLeaveTheFoldersBelowThatCannotBeReadToTheLogOfTheRun)
{
    AddFiles(1, {{.folder = FOLDER / "locked", .sCause = "Permission denied"}});

    EXPECT_THAT(m_creation.CountImages(FOLDER, {}), Optional(FieldsAre(1U, 1U)));

    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CReferenceCreationTest, shouldNotCountTheImagesAfterAStop)
{
    AddFiles(3);
    std::stop_source stopSource;
    m_lister.SetOnList([&stopSource] { stopSource.request_stop(); });

    EXPECT_FALSE(m_creation.CountImages(FOLDER, stopSource.get_token()).has_value());
    EXPECT_FALSE(m_creation.CountImages(FOLDER, stopSource.get_token()).has_value());
    // The second call did not even look.
    EXPECT_THAT(m_lister.GetListedFolders(), SizeIs(1));
}

TEST_F(CReferenceCreationTest, shouldNotCountTheImagesWhenTheStopComesAfterTheListing)
{
    std::stop_source stopSource;
    m_lister.SetOnListed([&stopSource] { stopSource.request_stop(); });

    EXPECT_FALSE(m_creation.CountImages("/missing", stopSource.get_token()).has_value());
}

TEST_F(CReferenceCreationTest, shouldRefuseAnEmptyNameBeforeLookingForTheImages)
{
    AddFiles(5);

    EXPECT_THROW(static_cast<void>(m_creation.Run(Mode::Dataset, "", FOLDER, [](size_t, size_t) {}, {})), std::invalid_argument);

    EXPECT_THAT(m_lister.GetListedFolders(), IsEmpty());
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CReferenceCreationTest, shouldReadEveryImageInNameOrderUpToTheMaximum)
{
    AddFiles(300);

    static_cast<void>(Run());

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAreArray(NameFiles(1, 300)));
}

TEST_F(CReferenceCreationTest, shouldLeaveOutTheMiddleOneOf301Images)
{
    AddFiles(301);

    static_cast<void>(Run());

    std::vector<std::filesystem::path> files = NameFiles(1, 301);
    files.erase(files.begin() + 150);
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAreArray(files));
}

TEST_F(CReferenceCreationTest, shouldSpreadTheImagesEvenlyFromTheFirstToTheLast)
{
    AddFiles(1000);

    static_cast<void>(Run());

    // The steps are 999 / 299 = 3.34 long.
    const std::vector<std::filesystem::path> files = m_reader.GetReadFiles();
    ASSERT_THAT(files, SizeIs(300));
    EXPECT_THAT(std::vector(files.begin(), files.begin() + 6), ElementsAre(NameFile(1), NameFile(4), NameFile(8), NameFile(11), NameFile(14), NameFile(18)));
    EXPECT_THAT(std::vector(files.end() - 3, files.end()), ElementsAre(NameFile(993), NameFile(997), NameFile(1000)));
    EXPECT_THAT(m_reports, Each(Field(&Report::total, 300U)));
}

TEST_F(CReferenceCreationTest, shouldUseTheNewReferenceInItsModeFromThenOn)
{
    AddNuts(ENOUGH);

    const CreationResult result = Run({}, Mode::Live);

    ASSERT_TRUE(result.has_value());
    EXPECT_THAT(result->info, FieldsAre("너트", ENOUGH, NOW));
    EXPECT_EQ(result->excludedCount, 0U);
    EXPECT_THAT(m_references.GetInfo(Mode::Live), Optional(FieldsAre("너트", ENOUGH, NOW)));
    EXPECT_EQ(m_references.Get(Mode::Dataset), m_pOldReference);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reference_created mode=live reference=너트 image_count=20 excluded_count=0"));
}

TEST_F(CReferenceCreationTest, shouldLeaveOutImagesThatAreUnreadableOrShowNoPart)
{
    AddNuts(ENOUGH + 2);
    m_reader.RemoveImage(NameFile(1));
    m_reader.SetImage(NameFile(5), DrawSubject(NutSubject::Nothing));

    const CreationResult result = Run();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->info.iImageCount, 20);
    EXPECT_EQ(result->excludedCount, 2U);
    EXPECT_THAT(m_references.GetInfo(Mode::Dataset), Optional(FieldsAre("너트", 20, NOW)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reference_created mode=dataset reference=너트 image_count=20 excluded_count=2"));
}

TEST_F(CReferenceCreationTest, shouldReadAgainOnlyTheImagesThatShowAPart)
{
    AddNuts(6);
    m_reader.RemoveImage(NameFile(1));
    m_reader.SetImage(NameFile(5), DrawSubject(NutSubject::Nothing));

    static_cast<void>(Run());

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(NameFile(1), NameFile(2), NameFile(3), NameFile(4), NameFile(5), NameFile(6),
                                                     NameFile(2), NameFile(3), NameFile(4), NameFile(6)));
}

TEST_F(CReferenceCreationTest, shouldLeaveOutAnImageThatIsGoneInTheSecondReading)
{
    AddNuts(ENOUGH + 1);
    m_reader.SetOnRead([this](const std::filesystem::path& file) {
        if (IsSecondReading(ENOUGH + 1) && file == NameFile(3))
        {
            m_reader.RemoveImage(file);
        }
    });

    const CreationResult result = Run();

    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->info.iImageCount, 20);
    EXPECT_EQ(result->excludedCount, 1U);
}

TEST_F(CReferenceCreationTest, shouldTellHowManyImagesAreUsableWhenTheyAreTooFew)
{
    AddNuts(ENOUGH + 1);
    m_reader.RemoveImage(NameFile(1));
    m_reader.SetImage(NameFile(5), DrawSubject(NutSubject::Nothing));

    const CreationResult result = Run();

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), VariantWith<TooFewImages>(FieldsAre(19U)));
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] too_few_images usable_count=19 cause="fewer than 20 usable images in /images/nuts")"));
}

TEST_F(CReferenceCreationTest, shouldHaveNoUsableImageInAFolderWithoutImages)
{
    AddFiles(0);
    const CreationResult emptyResult = Run();
    m_lister.SetFiles("/images", {});
    const CreationResult missingResult = m_creation.Run(Mode::Dataset, "너트", "/missing", [](size_t, size_t) { FAIL() << "There is nothing to handle."; }, {});

    ASSERT_FALSE(emptyResult.has_value() || missingResult.has_value());
    EXPECT_THAT(emptyResult.error(), VariantWith<TooFewImages>(FieldsAre(0U)));
    EXPECT_THAT(missingResult.error(), VariantWith<TooFewImages>(FieldsAre(0U)));
    EXPECT_THAT(m_reports, IsEmpty());
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] too_few_images usable_count=0 cause="no image files in /images/nuts")",
                                                 R"([warning] too_few_images usable_count=0 cause="cannot read /missing: No such file or directory")"));
}

TEST_F(CReferenceCreationTest, shouldLogWhenTheFolderMayNotBeRead)
{
    m_lister.SetUnreadable(FOLDER, "Operation not permitted");

    EXPECT_FALSE(Run().has_value());

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] too_few_images usable_count=0 cause="cannot read /images/nuts: Operation not permitted")"));
}

TEST_F(CReferenceCreationTest, shouldLogTheFoldersBelowThatCannotBeReadAndUseTheRest)
{
    AddNuts(ENOUGH, {{.folder = FOLDER / "locked", .sCause = "Permission denied"}, {.folder = FOLDER / "z", .sCause = "Permission denied"}});

    EXPECT_TRUE(Run().has_value());

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folders_skipped skipped_count=2 folder=/images/nuts/locked cause="Permission denied")",
                                                 "[info] reference_created mode=dataset reference=너트 image_count=20 excluded_count=0"));
}

TEST_F(CReferenceCreationTest, shouldLogTheFoldersBelowEvenWhenTheRestHasNoImages)
{
    AddFiles(0, {{.folder = FOLDER / "locked", .sCause = "Permission denied"}});

    EXPECT_FALSE(Run().has_value());

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folders_skipped skipped_count=1 folder=/images/nuts/locked cause="Permission denied")",
                                                 R"([warning] too_few_images usable_count=0 cause="no image files in /images/nuts")"));
}

TEST_F(CReferenceCreationTest, shouldNameTheFirstImageOfAnotherSize)
{
    AddNuts(6);
    m_reader.RemoveImage(NameFile(1));
    m_reader.SetImage(NameFile(4), cv::Mat{500, 700, CV_8UC3, cv::Scalar::all(20)});
    m_reader.SetImage(NameFile(6), cv::Mat{700, 500, CV_8UC3, cv::Scalar::all(20)});

    const CreationResult result = Run();

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), VariantWith<ImageSizeDiffers>(FieldsAre(NameFile(4))));
    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(4));
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] image_size_differs file=/images/nuts/4.png cause="700x500 instead of 700x700")"));
}

TEST_F(CReferenceCreationTest, shouldNameAnImageWhoseSizeChangesBeforeTheSecondReading)
{
    AddNuts(5);
    m_reader.SetOnRead([this](const std::filesystem::path& file) {
        if (IsSecondReading(5) && file == NameFile(3))
        {
            m_reader.SetImage(file, cv::Mat{500, 700, CV_8UC3, cv::Scalar::all(20)});
        }
    });

    const CreationResult result = Run();

    ASSERT_FALSE(result.has_value());
    EXPECT_THAT(result.error(), VariantWith<ImageSizeDiffers>(FieldsAre(NameFile(3))));
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] image_size_differs file=/images/nuts/3.png cause="700x500 instead of 700x700")"));
}

TEST_F(CReferenceCreationTest, shouldKeepTheOldReferenceWhenTheNewOneCannotBeSaved)
{
    AddNuts(ENOUGH);
    m_repository.SetSaveResult(std::unexpected{"disk full"});

    const CreationResult result = Run();

    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(std::holds_alternative<ReferenceNotSaved>(result.error()));
    EXPECT_EQ(m_references.Get(Mode::Dataset), m_pOldReference);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([error] reference_not_saved mode=dataset cause="disk full")"));
}

TEST_F(CReferenceCreationTest, shouldReportEveryImageThatIsPassedAsHalfInEachReading)
{
    AddFiles(4);
    static_cast<void>(Run());
    ASSERT_FALSE(m_reports.empty());
    EXPECT_THAT(m_reports.front(), FieldsAre(0U, 4U, 0U)) << "The first report comes before the first read.";
    EXPECT_THAT(GetSteps(), ElementsAre(0U, 1U, 2U, 3U, 4U));
    EXPECT_THAT(m_reports, Each(Field(&Report::total, 4U)));

    m_reports.clear();
    AddFiles(5);
    static_cast<void>(Run());
    EXPECT_THAT(GetSteps(), ElementsAre(0U, 1U, 2U, 3U, 4U, 5U));
    EXPECT_THAT(m_reports, Each(Field(&Report::total, 5U)));
}

TEST_F(CReferenceCreationTest, shouldReportTheProgressAlongWithTheReads)
{
    AddNuts(6);
    m_reader.RemoveImage(NameFile(2));
    m_reader.SetImage(NameFile(5), DrawSubject(NutSubject::Nothing));
    std::vector<size_t> doneAtReads;
    m_reader.SetOnRead([&](const std::filesystem::path&) { doneAtReads.push_back(m_reports.back().done); });

    static_cast<void>(Run());

    // The second reading starts from half, and passes the images 2 and 5 without reading them.
    EXPECT_THAT(doneAtReads, ElementsAre(0U, 0U, 1U, 1U, 2U, 2U, 3U, 4U, 4U, 5U));
    EXPECT_THAT(GetSteps(), ElementsAre(0U, 1U, 2U, 3U, 4U, 5U, 6U));
}

/** @brief A creation that somebody stops, and what it had done by then. */
class CReferenceCreationStopTest : public CReferenceCreationTest
{
protected:
    /** @brief Run until the stop that was arranged before, and check that it leaves everything as it was within a second. */
    void ExpectStop()
    {
        const CreationResult result = Run(m_stopSource.get_token());
        const auto returnedAt = std::chrono::steady_clock::now();

        ASSERT_TRUE(m_stopSource.stop_requested());
        ASSERT_FALSE(result.has_value());
        EXPECT_TRUE(std::holds_alternative<CreationCancelled>(result.error()));
        EXPECT_LT(returnedAt - m_stoppedAt, std::chrono::seconds{1});
        ExpectNothingChanged();
        EXPECT_THAT(m_logger.GetLines(), IsEmpty());
    }

    void Stop()
    {
        m_stoppedAt = std::chrono::steady_clock::now();
        m_stopSource.request_stop();
    }

    /** @brief Arrange a stop in the middle of a read, counted from 1 through both readings. */
    void StopAtRead(size_t number)
    {
        m_reader.SetOnRead([this, number](const std::filesystem::path&) {
            if (m_reader.GetReadFiles().size() == number)
            {
                Stop();
            }
        });
    }

    std::stop_source m_stopSource;
    std::chrono::steady_clock::time_point m_stoppedAt;
};

TEST_F(CReferenceCreationStopTest, shouldNotTouchTheFolderAfterAStop)
{
    AddNuts(ENOUGH);
    Stop();

    ExpectStop();

    EXPECT_THAT(m_lister.GetListedFolders(), IsEmpty());
    EXPECT_THAT(m_reports, IsEmpty());
}

TEST_F(CReferenceCreationStopTest, shouldStopWhileLookingForTheImages)
{
    AddNuts(ENOUGH);
    m_lister.SetOnList([this] { Stop(); });

    ExpectStop();

    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
}

TEST_F(CReferenceCreationStopTest, shouldNotTakeALateStopForAFolderWithoutImages)
{
    // Nobody filled the folder, so it cannot be read.
    m_lister.SetOnListed([this] { Stop(); });

    ExpectStop();
}

TEST_F(CReferenceCreationStopTest, shouldStopInTheFirstReading)
{
    AddNuts(ENOUGH);
    StopAtRead(4);

    ExpectStop();

    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(4));
}

TEST_F(CReferenceCreationStopTest, shouldStopBetweenTheReadings)
{
    // So many that the calculation there takes longer than a second when it does not hear the stop.
    static constexpr size_t COUNT = CReferenceCreation::MAXIMUM_IMAGES;
    AddNuts(COUNT);
    m_onReport = [this](const Report& report) {
        if (report.readCount == COUNT)
        {
            Stop();
        }
    };

    ExpectStop();

    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(COUNT));
}

TEST_F(CReferenceCreationStopTest, shouldStopInTheSecondReading)
{
    AddNuts(ENOUGH);
    StopAtRead(ENOUGH + 4);

    ExpectStop();

    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(ENOUGH + 4));
}

TEST_F(CReferenceCreationStopTest, shouldStopInTheLastCalculation)
{
    // So many that the calculation takes longer than a second when it does not hear the stop.
    AddNuts(120);
    std::chrono::steady_clock::time_point lastReadAt;
    m_reader.SetOnRead([&lastReadAt](const std::filesystem::path&) { lastReadAt = std::chrono::steady_clock::now(); });
    m_onReport = [this](const Report& report) {
        if (report.done == report.total)
        {
            Stop();
        }
    };

    ExpectStop();

    EXPECT_THAT(m_reader.GetReadFiles(), SizeIs(2 * 120));
    EXPECT_LT(m_stoppedAt - lastReadAt, std::chrono::seconds{1}) << "The progress must reach the total before the calculation.";
}

TEST_F(CReferenceCreationStopTest, shouldNotBlameAnImageThatIsReadDuringTheStop)
{
    AddNuts(5);
    m_reader.SetImage(NameFile(3), cv::Mat{500, 700, CV_8UC3, cv::Scalar::all(20)});
    StopAtRead(3);

    ExpectStop();
}
