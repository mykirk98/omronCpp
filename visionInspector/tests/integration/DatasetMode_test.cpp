#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <map>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <unistd.h>

#include "CsvResultWriter.h"
#include "CurrentBasis.h"
#include "DatasetInspection.h"
#include "FakeClock.h"
#include "FakeLogger.h"
#include "FakeSessionObserver.h"
#include "FolderSelection.h"
#include "ImageFiles.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Notice.h"
#include "NutImage.h"
#include "NutReference.h"
#include "ReferenceBuilder.h"
#include "ReferenceCreation.h"
#include "ReferenceFiles.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"
#include "Reinspection.h"
#include "ResultExport.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "SettingsFile.h"
#include "SettingsKeeper.h"
#include "Startup.h"
#include "Summary.h"

using testing::Each;
using testing::ElementsAre;
using testing::Ge;
using testing::IsEmpty;
using testing::Le;
using testing::SizeIs;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};
static const std::string REFERENCE_NAME = "금속 너트";

// The byte order mark and the names of the columns, from docs/inspection/spec.md, section 7.
static constexpr std::string_view BYTE_ORDER_MARK{"\xEF\xBB\xBF"};
static constexpr std::string_view COLUMN_NAMES{"number,image,verdict,reason,defect_count,truth,sensitivity,reference"};

// A point of the nut between its bevel and its edge, with room for a spot around it.
static const cv::Point2d ON_BODY{155.0, 0.0};

// Radius of a stain. The weak one is OK at the lowest sensitivity and NG at the highest, like every radius from 1.45 to 1.75.
static constexpr double CLEAR_STAIN = 25.0;
static constexpr double WEAK_STAIN = 1.6;

/** @brief One line of a result file: the value of every column, by the name of the column. */
using CsvLine = std::map<std::string, std::string>;

namespace
{
/**
 * @brief The dataset mode of the program, put together as `main.cpp` does it but without the screen and its threads. Another object with the same folder is the next start of the program.
 */
class CDatasetProgram final
{
public:
    /**
     * @param programFolder Full path of the folder that the program keeps its files in.
     */
    explicit CDatasetProgram(const std::filesystem::path& programFolder)
        : m_referenceFiles{programFolder},
          m_settingsFile{programFolder},
          m_resultWriter{programFolder / "results"}
    {
    }

    /**
     * @brief Load what the last start left in the folder, as the program does before anything else.
     * @return What the program starts with.
     */
    StartupOutcome Start()
    {
        return m_startup.Run({}).value();
    }

    /**
     * @brief Select the folder with the images to inspect.
     * @param folder Full path of the folder.
     * @return Number of images, or a notice when there are none.
     */
    FolderSelectionOutcome SelectFolder(const std::filesystem::path& folder)
    {
        return m_folderSelection.Run(folder, {});
    }

    /**
     * @brief Change the sensitivity.
     * @param iLevel Level, valid from `CSensitivity::LOWEST` to `CSensitivity::HIGHEST`.
     */
    void SetSensitivity(int iLevel)
    {
        m_settings.SetSensitivity(CSensitivity::FromLevel(iLevel).value());
    }

    /**
     * @brief Make a reference with the name `REFERENCE_NAME`.
     * @param normalFolder Full path of the folder with the normal images.
     * @return The new reference, or why there is none.
     */
    [[nodiscard]] std::expected<ReferenceCreated, ReferenceCreationFailure> MakeReference(const std::filesystem::path& normalFolder)
    {
        return m_referenceCreation.Run(Mode::Dataset, REFERENCE_NAME, normalFolder, [](size_t, size_t) {}, {});
    }

    /**
     * @brief Inspect the images of the list, as the start button does.
     * @return Whether every image has a verdict, and a notice about the unreadable ones.
     */
    InspectionOutcome Inspect()
    {
        return m_inspection.Run({});
    }

    /** @brief Judge every inspected image again with the reference and the sensitivity of now. */
    [[nodiscard]] bool Reinspect()
    {
        return m_reinspection.Run([](size_t, size_t) {}, {});
    }

    /**
     * @brief Save the results of the list.
     * @return Full path of the new file, or a notice when it could not be written.
     */
    [[nodiscard]] std::expected<std::filesystem::path, Notice> SaveResults()
    {
        return m_resultExport.Run();
    }

    /**
     * @brief Read the list.
     * @return Every line in its order.
     */
    [[nodiscard]] const std::vector<InspectionItem>& GetItems() const noexcept
    {
        return m_session.GetItems();
    }

    /**
     * @brief Read the summary above the list.
     * @return Counts and rates of the list.
     */
    [[nodiscard]] Summary GetSummary() const
    {
        return m_session.GetSummary();
    }

private:
    static constexpr bool CAMERA_SDK = false; ///< The dataset mode works without it

    // Each member uses only those above it, which therefore live longer.
    CFakeLogger m_logger;
    const CFakeClock m_clock{NOW};
    const CImageFiles m_imageFiles;
    CReferenceFiles m_referenceFiles;
    CSettingsFile m_settingsFile;
    CCsvResultWriter m_resultWriter;
    CFakeSessionObserver m_screenList;

    CSettingsKeeper m_settings{m_settingsFile, m_logger};
    CReferenceShelf m_references{m_referenceFiles, m_logger};
    CInspectionSession m_session{m_screenList};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};

    CStartup m_startup{m_settings, m_references, m_session, {.lister = m_imageFiles, .logger = m_logger}, CAMERA_SDK};
    CFolderSelection m_folderSelection{m_imageFiles, m_session, m_settings, m_logger};
    CReferenceCreation m_referenceCreation{m_imageFiles, m_imageFiles, m_references, m_clock, m_logger};
    CDatasetInspection m_inspection{m_session, m_basis, m_imageFiles, m_logger};
    CReinspection m_reinspection{m_session, m_basis, m_imageFiles, m_logger};
    CResultExport m_resultExport{m_session, m_resultWriter, m_clock, m_logger};
};
} // namespace

/** @brief Find the folder of the MVTec AD dataset, which the repository may not contain. */
static std::optional<std::filesystem::path> FindDataset()
{
    const char* const pszFolder = std::getenv("MVTEC_AD_DIR");
    return pszFolder != nullptr && *pszFolder != '\0' ? std::optional<std::filesystem::path>{pszFolder} : std::nullopt;
}

static void SaveImage(const std::filesystem::path& file, const NutImage& nut)
{
    std::filesystem::create_directories(file.parent_path());
    if (!cv::imwrite(file.string(), DrawNutImage(nut)))
    {
        throw std::runtime_error{"Cannot write " + file.string()};
    }
}

/** @brief Save just enough images for a reference, each nut with a place, an angle and a noise of its own. */
static void SaveNormalImages(const std::filesystem::path& folder)
{
    for (size_t index = 0; index < CReferenceBuilder::MINIMUM_IMAGES; ++index)
    {
        const double number = static_cast<double>(index);
        NutImage nut = DescribeNut();
        nut.center += 20.0 * cv::Point2d{std::cos(number), std::sin(number)};
        nut.angle = 37.0 * number;
        // More noise than on the inspected nuts, so that a normal one of them clearly fits.
        nut.noise = 4.0;
        nut.noiseSeed = 1000 + index;
        SaveImage(folder / (std::to_string(index) + ".png"), nut);
    }
}

/** @brief Describe a nut with a dark spot. */
static NutImage DescribeStainedNut(double radius)
{
    NutImage nut = DescribeNut();
    nut.stains = {{.center = ON_BODY, .radius = radius}};
    return nut;
}

/** @brief Save images that together get every verdict, in folders that tell the truth about them. */
static void SaveImagesOfEveryKind(const std::filesystem::path& folder)
{
    NutImage bar = DescribeNut();
    bar.subject = NutSubject::OtherObject;
    SaveImage(folder / "bar" / "1.png", bar);
    SaveImage(folder / "good" / "2.png", DescribeNut());
    SaveImage(folder / "good" / "10.png", DescribeNut());
    SaveImage(folder / "large" / "1.png", DescribeNut(2));
    SaveImage(folder / "stain" / "1.png", DescribeStainedNut(CLEAR_STAIN));
    SaveImage(folder / "stain" / "2.png", DescribeStainedNut(WEAK_STAIN));
    std::ofstream{folder / "stain" / "3.png"} << "not an image";
}

static std::vector<std::string> SplitCells(std::string_view line)
{
    std::vector<std::string> cells;
    for (const auto cell : std::views::split(line, ','))
    {
        cells.emplace_back(cell.begin(), cell.end());
    }
    return cells;
}

/** @brief Read a result file back. No value in these tests needs quotes, so every comma is the end of a cell. */
static std::vector<CsvLine> ReadResults(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    std::string sLine;
    std::getline(stream, sLine);
    EXPECT_EQ(sLine, std::string{BYTE_ORDER_MARK}.append(COLUMN_NAMES));

    const std::vector<std::string> columns = SplitCells(COLUMN_NAMES);
    std::vector<CsvLine> lines;
    while (std::getline(stream, sLine))
    {
        const std::vector<std::string> cells = SplitCells(sLine);
        if (cells.size() != columns.size())
        {
            throw std::runtime_error{"This line does not have a cell for every column: " + sLine};
        }

        CsvLine line;
        for (size_t index = 0; index < columns.size(); ++index)
        {
            line[columns[index]] = cells[index];
        }
        lines.push_back(line);
    }
    return lines;
}

static std::vector<std::string> GetColumn(const std::vector<CsvLine>& lines, const std::string& sColumn)
{
    std::vector<std::string> values;
    for (const CsvLine& line : lines)
    {
        values.push_back(line.at(sColumn));
    }
    return values;
}

/** @brief Pick the lines that have a value in a column. */
static std::vector<CsvLine> PickLines(const std::vector<CsvLine>& lines, const std::string& sColumn, const std::string& sValue)
{
    std::vector<CsvLine> picked;
    for (const CsvLine& line : lines)
    {
        if (line.at(sColumn) == sValue)
        {
            picked.push_back(line);
        }
    }
    return picked;
}

/** @brief Expect that a result file tells the same as a list in which every image is inspected. */
static void ExpectSameAsList(const std::vector<CsvLine>& lines, const CDatasetProgram& program)
{
    static const std::map<Verdict, std::string> verdictNames{{Verdict::Ok, "OK"}, {Verdict::Ng, "NG"}, {Verdict::NotJudged, "NOT_JUDGED"}, {Verdict::Unreadable, "UNREADABLE"}};
    const std::vector<InspectionItem>& items = program.GetItems();
    ASSERT_EQ(lines.size(), items.size());
    for (size_t index = 0; index < items.size(); ++index)
    {
        SCOPED_TRACE(items[index].sName);
        const CInspectionResult& result = items[index].result.value();
        EXPECT_EQ(lines[index].at("number"), std::to_string(index + 1));
        EXPECT_EQ(lines[index].at("image"), items[index].file.string());
        EXPECT_EQ(lines[index].at("verdict"), verdictNames.at(result.GetVerdict()));
        EXPECT_EQ(lines[index].at("defect_count"), std::to_string(result.GetRegions().size()));
    }

    const Summary summary = program.GetSummary();
    EXPECT_EQ(lines.size(), summary.inspectedCount);
    EXPECT_THAT(PickLines(lines, "verdict", "OK"), SizeIs(summary.okCount));
    EXPECT_THAT(PickLines(lines, "verdict", "NG"), SizeIs(summary.ngCount));
    EXPECT_THAT(PickLines(lines, "verdict", "NOT_JUDGED"), SizeIs(summary.notJudgedCount));
    EXPECT_THAT(PickLines(lines, "verdict", "UNREADABLE"), SizeIs(summary.unreadableCount));
}

static std::vector<std::string> GetNames(const std::vector<InspectionItem>& items)
{
    std::vector<std::string> names;
    for (const InspectionItem& item : items)
    {
        names.push_back(item.sName);
    }
    return names;
}

static std::vector<std::optional<CInspectionResult>> GetResults(const std::vector<InspectionItem>& items)
{
    std::vector<std::optional<CInspectionResult>> results;
    for (const InspectionItem& item : items)
    {
        results.push_back(item.result);
    }
    return results;
}

/** @brief A folder for the files of the program and for the images of a test. */
class CDatasetModeTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-dataset-mode-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    [[nodiscard]] std::filesystem::path GetProgramFolder() const
    {
        return m_folder / "VisionInspector";
    }

    [[nodiscard]] std::filesystem::path GetNormalFolder() const
    {
        return m_folder / "normal";
    }

    [[nodiscard]] std::filesystem::path GetImageFolder() const
    {
        return m_folder / "images";
    }

private:
    std::filesystem::path m_folder;
};

TEST_F(CDatasetModeTest, shouldSaveWhatTheListShowsBeforeAndAfterJudgingAgain)
{
    SaveNormalImages(GetNormalFolder());
    SaveImagesOfEveryKind(GetImageFolder());
    CDatasetProgram program{GetProgramFolder()};
    program.Start();
    program.SetSensitivity(CSensitivity::LOWEST);

    EXPECT_EQ(program.SelectFolder(GetImageFolder()).imageCount, 7U);
    ASSERT_TRUE(program.MakeReference(GetNormalFolder()).has_value());
    EXPECT_TRUE(program.Inspect().bCompleted);

    const std::vector<CsvLine> lines = ReadResults(program.SaveResults().value());
    ExpectSameAsList(lines, program);
    EXPECT_THAT(GetNames(program.GetItems()), ElementsAre("bar/1.png", "good/2.png", "good/10.png", "large/1.png", "stain/1.png", "stain/2.png", "stain/3.png"));
    EXPECT_THAT(GetColumn(lines, "verdict"), ElementsAre("NOT_JUDGED", "OK", "OK", "NOT_JUDGED", "NG", "OK", "UNREADABLE"));
    EXPECT_THAT(GetColumn(lines, "reason"), ElementsAre("PART_NOT_FOUND", "", "", "SIZE_DIFFERS", "", "", ""));
    EXPECT_THAT(GetColumn(lines, "truth"), ElementsAre("defect", "good", "good", "defect", "defect", "defect", "defect"));
    EXPECT_THAT(GetColumn(lines, "sensitivity"), Each("1"));
    EXPECT_THAT(GetColumn(lines, "reference"), Each(REFERENCE_NAME));

    program.SetSensitivity(CSensitivity::HIGHEST);
    EXPECT_TRUE(program.Reinspect());

    const std::vector<CsvLine> newLines = ReadResults(program.SaveResults().value());
    ExpectSameAsList(newLines, program);
    EXPECT_THAT(GetColumn(newLines, "verdict"), ElementsAre("NOT_JUDGED", "OK", "OK", "NOT_JUDGED", "NG", "NG", "UNREADABLE"));
    EXPECT_THAT(GetColumn(newLines, "sensitivity"), Each("10"));
}

TEST_F(CDatasetModeTest, shouldStartAgainWithEverythingButTheVerdicts)
{
    SaveNormalImages(GetNormalFolder());
    SaveImage(GetImageFolder() / "1.png", DescribeNut());
    SaveImage(GetImageFolder() / "2.png", DescribeStainedNut(CLEAR_STAIN));
    std::filesystem::path resultFile;
    {
        CDatasetProgram program{GetProgramFolder()};
        program.Start();
        program.SelectFolder(GetImageFolder());
        program.SetSensitivity(7);
        ASSERT_TRUE(program.MakeReference(GetNormalFolder()).has_value());
        program.Inspect();
        ASSERT_EQ(program.GetSummary().inspectedCount, 2U);
        resultFile = program.SaveResults().value();
    }

    CDatasetProgram program{GetProgramFolder()};
    const StartupOutcome outcome = program.Start();

    EXPECT_THAT(outcome.notices, IsEmpty());
    EXPECT_EQ(outcome.settings.mode, Mode::Dataset);
    EXPECT_EQ(outcome.settings.datasetFolder, GetImageFolder());
    EXPECT_EQ(outcome.settings.sensitivity.GetLevel(), 7);
    ASSERT_TRUE(outcome.datasetReference.has_value());
    EXPECT_EQ(outcome.datasetReference->sName, REFERENCE_NAME);
    EXPECT_EQ(outcome.datasetReference->iImageCount, 20);
    EXPECT_EQ(outcome.datasetReference->createdAt, NOW);
    EXPECT_FALSE(outcome.liveReference.has_value());
    EXPECT_THAT(GetNames(program.GetItems()), ElementsAre("1.png", "2.png"));
    EXPECT_THAT(GetResults(program.GetItems()), Each(std::nullopt));
    EXPECT_THAT(ReadResults(resultFile), SizeIs(2));
}

TEST_F(CDatasetModeTest, shouldInspectWithAReferenceWhoseImagesAreGone)
{
    SaveNormalImages(GetNormalFolder());
    SaveImage(GetImageFolder() / "1.png", DescribeNut());
    SaveImage(GetImageFolder() / "2.png", DescribeStainedNut(CLEAR_STAIN));
    CDatasetProgram program{GetProgramFolder()};
    program.Start();
    program.SelectFolder(GetImageFolder());
    ASSERT_TRUE(program.MakeReference(GetNormalFolder()).has_value());

    std::filesystem::remove_all(GetNormalFolder());
    program.Inspect();
    CDatasetProgram nextProgram{GetProgramFolder()};
    nextProgram.Start();
    nextProgram.Inspect();

    const std::vector<std::optional<CInspectionResult>> results = GetResults(program.GetItems());
    ASSERT_THAT(results, SizeIs(2));
    EXPECT_EQ(results[0].value().GetVerdict(), Verdict::Ok);
    EXPECT_EQ(results[1].value().GetVerdict(), Verdict::Ng);
    // The defect regions are the same too, so the reference came back from its file unchanged.
    EXPECT_EQ(GetResults(nextProgram.GetItems()), results);
}

/** @brief The metal nut of the MVTec AD dataset, for which the method was made. Without the dataset, its tests are skipped. */
class CMetalNutDatasetModeTest : public CDatasetModeTest
{
protected:
    void SetUp() override
    {
        CDatasetModeTest::SetUp();
        if (!FindDataset().has_value())
        {
            GTEST_SKIP() << "MVTEC_AD_DIR does not name the folder of the MVTec AD dataset.";
        }
    }
};

// The goal of docs/inspection/spec.md, section 9.1.
TEST_F(CMetalNutDatasetModeTest, shouldSaveResultsThatReachTheGoal)
{
    const std::filesystem::path metalNut = FindDataset().value() / "metal_nut";
    CDatasetProgram program{GetProgramFolder()};
    program.Start();

    EXPECT_EQ(program.SelectFolder(metalNut / "test").imageCount, 115U);
    const std::expected<ReferenceCreated, ReferenceCreationFailure> created = program.MakeReference(metalNut / "train" / "good");
    ASSERT_TRUE(created.has_value());
    EXPECT_EQ(created->info.iImageCount, 220);
    EXPECT_TRUE(program.Inspect().bCompleted);
    EXPECT_TRUE(program.Reinspect());

    const std::vector<CsvLine> lines = ReadResults(program.SaveResults().value());
    ExpectSameAsList(lines, program);
    EXPECT_THAT(GetColumn(lines, "sensitivity"), Each("5"));
    const std::vector<CsvLine> defects = PickLines(lines, "truth", "defect");
    EXPECT_THAT(defects, SizeIs(93));
    EXPECT_THAT(PickLines(defects, "verdict", "NG"), SizeIs(Ge(89U)));
    const std::vector<CsvLine> goods = PickLines(lines, "truth", "good");
    EXPECT_THAT(goods, SizeIs(22));
    EXPECT_THAT(PickLines(goods, "verdict", "NG"), SizeIs(Le(2U)));
}
