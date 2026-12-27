#include "CsvResultWriter.h"

#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <locale>
#include <map>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <unistd.h>

#include "IResultWriter.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "LocalTime.h"
#include "StorageFailure.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::StartsWith;
using testing::UnorderedElementsAre;

static constexpr LocalTime SAVED_AT{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 13, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540};

// The byte order mark and the names of the columns, as every file starts.
static const std::string START = "\xEF\xBB\xBFnumber,image,verdict,reason,defect_count,truth,sensitivity,reference\n";

/** @brief Make the line of an image that is OK, with a value in every column that such an image has. */
static ResultRow MakeRow()
{
    return ResultRow{.number = 1, .image = "/images/1.png", .verdict = Verdict::Ok, .reason = std::nullopt, .defectCount = 0, .truth = Truth::Good, .iSensitivity = 5, .sReferenceName = "metal_nut"};
}

static std::string ReadText(const std::filesystem::path& file)
{
    std::ifstream stream{file, std::ios::binary};
    return std::string(std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{});
}

static std::vector<std::string> ListNames(const std::filesystem::path& folder)
{
    std::vector<std::string> names;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{folder})
    {
        names.push_back(entry.path().filename().string());
    }

    return names;
}

/**
 * @brief Lets this process write only a few bytes to a file while this object lives, as if the disk were full.
 */
class CFullDisk final
{
public:
    CFullDisk()
        : m_fnOldHandler{std::signal(SIGXFSZ, SIG_IGN)} // The signal would end the process before the write could fail.
    {
        getrlimit(RLIMIT_FSIZE, &m_oldLimit);
        rlimit limit = m_oldLimit;
        limit.rlim_cur = 10;
        setrlimit(RLIMIT_FSIZE, &limit);
    }

    ~CFullDisk()
    {
        setrlimit(RLIMIT_FSIZE, &m_oldLimit);
        std::signal(SIGXFSZ, m_fnOldHandler);
    }

    CFullDisk(const CFullDisk&) = delete;
    CFullDisk& operator=(const CFullDisk&) = delete;
    CFullDisk(CFullDisk&&) = delete;
    CFullDisk& operator=(CFullDisk&&) = delete;

private:
    void (*m_fnOldHandler)(int);
    rlimit m_oldLimit{};
};

/**
 * @brief The way of a country that writes 1234 as `1.234`.
 */
class CGroupedNumbers final : public std::numpunct<char>
{
protected:
    [[nodiscard]] char do_thousands_sep() const override
    {
        return '.';
    }

    [[nodiscard]] std::string do_grouping() const override
    {
        return "\3";
    }
};

class CCsvResultWriterTest : public testing::Test
{
protected:
    void SetUp() override
    {
        // ctest runs tests at the same time, so each gets a folder of its own.
        std::string sFolder = std::filesystem::path{testing::TempDir()} / "vision-csv-result-writer-XXXXXX";
        ASSERT_NE(mkdtemp(sFolder.data()), nullptr);
        m_folder = sFolder;
        m_results = m_folder / "VisionInspector" / "results";
    }

    void TearDown() override
    {
        std::filesystem::remove_all(m_folder);
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Write(std::span<const ResultRow> rows) const
    {
        return CCsvResultWriter{m_results}.Write(SAVED_AT, rows);
    }

    /** @brief Write one line and read it back, without the line of the column names. */
    [[nodiscard]] std::string WriteAndReadRow(const ResultRow& row) const
    {
        const std::string sText = ReadText(Write(std::span{&row, 1}).value());
        EXPECT_TRUE(sText.starts_with(START));
        return sText.substr(START.size());
    }

    /** @brief Make a file in the results folder as an earlier save could have left it. */
    void MakeFile(const std::string& sName, const std::string& sText) const
    {
        std::filesystem::create_directories(m_results);
        std::ofstream{m_results / sName, std::ios::binary} << sText;
    }

    std::filesystem::path m_folder;
    std::filesystem::path m_results;
};

TEST_F(CCsvResultWriterTest, shouldNameTheFileAfterTheTimeInAFolderThatItCreates)
{
    ASSERT_FALSE(std::filesystem::exists(m_results));

    EXPECT_EQ(Write({}).value(), m_results / "2026-12-27_13-03-26.csv");

    EXPECT_THAT(ListNames(m_results), ElementsAre("2026-12-27_13-03-26.csv"));
}

TEST_F(CCsvResultWriterTest, shouldNumberTheNameInsteadOfReplacingAFile)
{
    MakeFile("2026-12-27_13-03-26.csv", "the first");

    EXPECT_EQ(Write({}).value(), m_results / "2026-12-27_13-03-26-2.csv");
    EXPECT_EQ(Write({}).value(), m_results / "2026-12-27_13-03-26-3.csv");

    EXPECT_EQ(ReadText(m_results / "2026-12-27_13-03-26.csv"), "the first");
    EXPECT_THAT(ListNames(m_results), UnorderedElementsAre("2026-12-27_13-03-26.csv", "2026-12-27_13-03-26-2.csv", "2026-12-27_13-03-26-3.csv"));
}

TEST_F(CCsvResultWriterTest, shouldNeverShareAFileWithAnotherProgramThatSavesAtTheSameTime)
{
    static constexpr size_t PROGRAMS = 8;
    static constexpr size_t SAVES = 20;
    std::vector<std::map<std::filesystem::path, std::string>> textsOfPrograms(PROGRAMS);

    {
        std::vector<std::jthread> programs;
        for (size_t program = 0; program < PROGRAMS; ++program)
        {
            programs.emplace_back([&, program] {
                for (size_t save = 0; save < SAVES; ++save)
                {
                    ResultRow row = MakeRow();
                    row.number = program * SAVES + save + 1;
                    const std::filesystem::path file = Write(std::span{&row, 1}).value_or("not written");
                    textsOfPrograms[program][file] = std::format("{}{},/images/1.png,OK,,0,good,5,metal_nut\n", START, row.number);
                }
            });
        }
    }

    std::map<std::filesystem::path, std::string> texts;
    for (const std::map<std::filesystem::path, std::string>& textsOfProgram : textsOfPrograms)
    {
        texts.insert(textsOfProgram.begin(), textsOfProgram.end());
    }
    EXPECT_EQ(texts.size(), PROGRAMS * SAVES);
    EXPECT_EQ(ListNames(m_results).size(), PROGRAMS * SAVES);
    for (const auto& [file, sText] : texts)
    {
        EXPECT_EQ(ReadText(file), sText) << file;
    }
}

TEST_F(CCsvResultWriterTest, shouldWriteOnlyTheColumnNamesWithoutImages)
{
    EXPECT_EQ(ReadText(Write({}).value()), START);
}

TEST_F(CCsvResultWriterTest, shouldWriteALineForEveryImageInTheirOrder)
{
    const std::vector<ResultRow> rows{
        {.number = 2, .image = "/images/good/2.png", .verdict = Verdict::Ok, .reason = std::nullopt, .defectCount = 0, .truth = Truth::Good, .iSensitivity = 1, .sReferenceName = "metal_nut"},
        {.number = 10, .image = "/images/bent/10.png", .verdict = Verdict::Ng, .reason = std::nullopt, .defectCount = 3, .truth = Truth::Defect, .iSensitivity = 10, .sReferenceName = "metal_nut"},
        {.number = 3, .image = "/images/3.png", .verdict = Verdict::NotJudged, .reason = NotJudgedReason::NoReference, .defectCount = 0, .truth = std::nullopt, .iSensitivity = 5, .sReferenceName = ""}};

    EXPECT_EQ(ReadText(Write(rows).value()), START + "2,/images/good/2.png,OK,,0,good,1,metal_nut\n"
                                                     "10,/images/bent/10.png,NG,,3,defect,10,metal_nut\n"
                                                     "3,/images/3.png,NOT_JUDGED,NO_REFERENCE,0,,5,\n");
}

TEST_F(CCsvResultWriterTest, shouldWriteEveryReasonOfAnImageThatWasNotJudged)
{
    ResultRow row = MakeRow();
    row.verdict = Verdict::NotJudged;

    row.reason = NotJudgedReason::NoReference;
    EXPECT_EQ(WriteAndReadRow(row), "1,/images/1.png,NOT_JUDGED,NO_REFERENCE,0,good,5,metal_nut\n");

    row.reason = NotJudgedReason::SizeDiffers;
    EXPECT_EQ(WriteAndReadRow(row), "1,/images/1.png,NOT_JUDGED,SIZE_DIFFERS,0,good,5,metal_nut\n");

    row.reason = NotJudgedReason::PartNotFound;
    EXPECT_EQ(WriteAndReadRow(row), "1,/images/1.png,NOT_JUDGED,PART_NOT_FOUND,0,good,5,metal_nut\n");
}

TEST_F(CCsvResultWriterTest, shouldWriteAnImageThatCouldNotBeRead)
{
    ResultRow row = MakeRow();
    row.verdict = Verdict::Unreadable;

    EXPECT_EQ(WriteAndReadRow(row), "1,/images/1.png,UNREADABLE,,0,good,5,metal_nut\n");
}

TEST_F(CCsvResultWriterTest, shouldKeepThePathOfAnImageInOneCell)
{
    ResultRow row = MakeRow();
    row.image = "/데이터셋/너트, \"금속\"/1.png";

    EXPECT_EQ(WriteAndReadRow(row), "1,\"/데이터셋/너트, \"\"금속\"\"/1.png\",OK,,0,good,5,metal_nut\n");
}

TEST_F(CCsvResultWriterTest, shouldWriteNumbersTheSameInEveryCountry)
{
    ResultRow row = MakeRow();
    row.number = 1234;
    row.verdict = Verdict::Ng;
    row.defectCount = 5678;
    const std::locale before = std::locale::global(std::locale{std::locale::classic(), new CGroupedNumbers});

    const std::filesystem::path file = Write(std::span{&row, 1}).value();

    std::locale::global(before);
    EXPECT_EQ(file.filename(), "2026-12-27_13-03-26.csv");
    EXPECT_EQ(ReadText(file), START + "1234,/images/1.png,NG,,5678,good,5,metal_nut\n");
}

TEST_F(CCsvResultWriterTest, shouldTellThatTheFolderCannotBeCreated)
{
    std::ofstream{m_folder / "VisionInspector"} << "a file";

    const std::expected<std::filesystem::path, StorageFailure> written = Write({});

    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().folder, m_results);
    EXPECT_THAT(written.error().sCause, StartsWith("cannot create " + m_results.string() + ": "));
    EXPECT_THAT(ListNames(m_folder), ElementsAre("VisionInspector"));
}

TEST_F(CCsvResultWriterTest, shouldLeaveNoFileInAFolderThatIsWriteProtected)
{
    if (geteuid() == 0)
    {
        GTEST_SKIP() << "No folder is write-protected for the administrator.";
    }
    std::filesystem::create_directories(m_results);
    std::filesystem::permissions(m_results, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);

    const std::expected<std::filesystem::path, StorageFailure> written = Write({});

    std::filesystem::permissions(m_results, std::filesystem::perms::owner_all);
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().folder, m_results);
    EXPECT_EQ(written.error().sCause, "cannot create " + (m_results / "2026-12-27_13-03-26.csv").string() + ": Permission denied");
    EXPECT_THAT(ListNames(m_results), IsEmpty());
}

TEST_F(CCsvResultWriterTest, shouldLeaveOnlyTheFilesBeforeWhenTheDiskGetsFull)
{
    MakeFile("2026-12-27_13-03-26.csv", "the first");
    std::expected<std::filesystem::path, StorageFailure> written;

    {
        const CFullDisk fullDisk;
        written = Write({});
    }

    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().folder, m_results);
    EXPECT_EQ(written.error().sCause, "cannot write " + (m_results / "2026-12-27_13-03-26-2.csv").string() + ": not everything was written: File too large");
    EXPECT_EQ(ReadText(m_results / "2026-12-27_13-03-26.csv"), "the first");
    EXPECT_THAT(ListNames(m_results), ElementsAre("2026-12-27_13-03-26.csv"));
}

struct TextValue
{
    std::string sName;    ///< Name of the test
    std::string sValue;   ///< Value of a column
    std::string sWritten; ///< The same value in the file
};

static void PrintTo(const TextValue& value, std::ostream* pStream)
{
    *pStream << value.sName;
}

class CCsvTextTest : public CCsvResultWriterTest,
                     public testing::WithParamInterface<TextValue>
{
};

TEST_P(CCsvTextTest, shouldKeepTheValueInOneCell)
{
    ResultRow row = MakeRow();
    row.sReferenceName = GetParam().sValue;

    EXPECT_EQ(WriteAndReadRow(row), "1,/images/1.png,OK,,0,good,5," + GetParam().sWritten + "\n");
}

/** @brief Get the name of a test from its value. */
static std::string GetName(const testing::TestParamInfo<TextValue>& info)
{
    return info.param.sName;
}

// The second Korean value is how macOS may write it, with a character for each letter of a syllable.
INSTANTIATE_TEST_SUITE_P(AsItIs, CCsvTextTest,
                         testing::Values(
                             TextValue{"Korean", "데이터셋 금속 너트", "데이터셋 금속 너트"},
                             TextValue{"KoreanByLetters", "\u1102\u1165\u1110\u1173", "\u1102\u1165\u1110\u1173"},
                             TextValue{"OtherSigns", "a b;c'd\\e\tf", "a b;c'd\\e\tf"}),
                         GetName);

INSTANTIATE_TEST_SUITE_P(InQuotes, CCsvTextTest,
                         testing::Values(
                             TextValue{"Comma", "너트, 금속", R"("너트, 금속")"},
                             TextValue{"Quotes", R"(a "good" nut)", R"("a ""good"" nut")"},
                             TextValue{"QuoteAtTheEnd", R"(3")", R"("3""")"},
                             TextValue{"LineFeed", "a\nb", "\"a\nb\""},
                             TextValue{"CarriageReturn", "Icon\r", "\"Icon\r\""},
                             TextValue{"AllOfThem", "\",\r\n\"", "\"\"\",\r\n\"\"\""}),
                         GetName);
