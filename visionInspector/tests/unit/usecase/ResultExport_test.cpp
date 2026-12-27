#include "ResultExport.h"

#include <cstddef>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "FakeClock.h"
#include "FakeLogger.h"
#include "FakeResultWriter.h"
#include "FakeSessionObserver.h"
#include "IResultWriter.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LocalTime.h"
#include "Notice.h"
#include "Reference.h"
#include "SampleReference.h"
#include "Sensitivity.h"
#include "StorageFailure.h"
#include "VerdictBasis.h"

using testing::ElementsAre;
using testing::FieldsAre;
using testing::IsEmpty;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 13, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540};
static const cv::Size IMAGE_SIZE{700, 700};
static const DefectRegion REGION{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

static CInspectionResult MakeNg(size_t defectCount)
{
    return CInspectionResult::Ng(IMAGE_SIZE, std::vector<DefectRegion>(defectCount, REGION));
}

static CInspectionResult MakeNotJudged(NotJudgedReason reason)
{
    return CInspectionResult::NotJudged(reason, IMAGE_SIZE);
}

static InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth = std::nullopt)
{
    return InspectionItem{.file = "/images/" + sName, .sName = sName, .truth = truth, .capturedAt = std::nullopt, .result = std::nullopt};
}

/** @brief Make a basis with a reference of the given name, or without a reference when there is no name. */
static VerdictBasis MakeBasis(int iLevel, const std::string& sReferenceName = "")
{
    VerdictBasis basis{.pReference = nullptr, .sensitivity = CSensitivity::FromLevel(iLevel).value()};
    if (!sReferenceName.empty())
    {
        basis.pReference = std::make_shared<const CReference>(MakeSampleReference(sReferenceName));
    }

    return basis;
}

/** @brief A session whose results are saved to memory. */
class CResultExportTest : public testing::Test
{
protected:
    /** @brief Fill the list and give its first images a result. */
    void Fill(const std::vector<InspectionItem>& items, const VerdictBasis& basis, const std::vector<CInspectionResult>& results)
    {
        m_session.Replace(items);
        const size_t first = m_session.BeginRun(basis);
        for (size_t index = 0; index < results.size(); ++index)
        {
            m_session.SetResult(first + index, results[index]);
        }
    }

    /** @brief Save, and read the lines that the file got; none when not exactly one file was written. */
    [[nodiscard]] std::vector<ResultRow> SaveRows()
    {
        const size_t oldCount = m_writer.GetWrites().size();
        EXPECT_TRUE(m_export.Run().has_value());
        const std::vector<WrittenResults> writes = m_writer.GetWrites();
        EXPECT_EQ(writes.size(), oldCount + 1);
        return writes.size() == oldCount + 1 ? writes.back().rows : std::vector<ResultRow>{};
    }

    CFakeSessionObserver m_observer;
    CInspectionSession m_session{m_observer};
    CFakeResultWriter m_writer;
    const CFakeClock m_clock{NOW};
    CFakeLogger m_logger;
    CResultExport m_export{m_session, m_writer, m_clock, m_logger};
};

TEST_F(CResultExportTest, shouldSaveOnlyInspectedImagesWithTheirNumbersInTheList)
{
    // Not in the order of their names, so a list that is sorted again is found out.
    Fill({MakeItem("e.png"), MakeItem("b.png"), MakeItem("d.png"), MakeItem("a.png"), MakeItem("c.png")}, MakeBasis(5), {});
    m_session.SetResult(3, UNREADABLE);
    m_session.SetResult(1, UNREADABLE);

    const std::vector<ResultRow> rows = SaveRows();

    ASSERT_EQ(rows.size(), 2U);
    EXPECT_EQ(rows[0].number, 2U);
    EXPECT_EQ(rows[0].image, "/images/b.png");
    EXPECT_EQ(rows[1].number, 4U);
    EXPECT_EQ(rows[1].image, "/images/a.png");
}

TEST_F(CResultExportTest, shouldSaveEveryValueOfImagesJudgedByAReference)
{
    Fill({MakeItem("good/1.png", Truth::Good), MakeItem("bent/1.png", Truth::Defect), MakeItem("bent/2.png", Truth::Defect), MakeItem("3.png"), MakeItem("good/4.png", Truth::Good)},
         MakeBasis(7, "너트"),
         {OK, MakeNg(3), MakeNotJudged(NotJudgedReason::SizeDiffers), MakeNotJudged(NotJudgedReason::PartNotFound), UNREADABLE});

    EXPECT_THAT(SaveRows(), ElementsAre(FieldsAre(1U, "/images/good/1.png", Verdict::Ok, std::nullopt, 0U, Truth::Good, 7, "너트"),
                                        FieldsAre(2U, "/images/bent/1.png", Verdict::Ng, std::nullopt, 3U, Truth::Defect, 7, "너트"),
                                        FieldsAre(3U, "/images/bent/2.png", Verdict::NotJudged, NotJudgedReason::SizeDiffers, 0U, Truth::Defect, 7, "너트"),
                                        FieldsAre(4U, "/images/3.png", Verdict::NotJudged, NotJudgedReason::PartNotFound, 0U, std::nullopt, 7, "너트"),
                                        FieldsAre(5U, "/images/good/4.png", Verdict::Unreadable, std::nullopt, 0U, Truth::Good, 7, "너트")));
}

TEST_F(CResultExportTest, shouldLeaveTheReferenceNameEmptyWithoutAReference)
{
    Fill({MakeItem("1.png")}, MakeBasis(2), {MakeNotJudged(NotJudgedReason::NoReference)});

    EXPECT_THAT(SaveRows(), ElementsAre(FieldsAre(1U, "/images/1.png", Verdict::NotJudged, NotJudgedReason::NoReference, 0U, std::nullopt, 2, "")));
}

TEST_F(CResultExportTest, shouldSaveWhatTheVerdictsWereMadeWithLast)
{
    Fill({MakeItem("1.png"), MakeItem("2.png")}, MakeBasis(3, "old"), {OK});
    EXPECT_THAT(SaveRows(), ElementsAre(FieldsAre(1U, "/images/1.png", Verdict::Ok, std::nullopt, 0U, std::nullopt, 3, "old")));

    m_session.ReplaceResults({MakeNg(1)}, MakeBasis(8, "new"));

    EXPECT_THAT(SaveRows(), ElementsAre(FieldsAre(1U, "/images/1.png", Verdict::Ng, std::nullopt, 1U, std::nullopt, 8, "new")));
}

TEST_F(CResultExportTest, shouldNameTheFileAfterTheTimeOfSaving)
{
    Fill({MakeItem("1.png")}, MakeBasis(5), {UNREADABLE});

    static_cast<void>(m_export.Run());

    const std::vector<WrittenResults> writes = m_writer.GetWrites();
    ASSERT_EQ(writes.size(), 1U);
    EXPECT_EQ(writes.front().savedAt, NOW);
}

TEST_F(CResultExportTest, shouldReturnTheFileAndLogItWithTheNumberOfItsLines)
{
    Fill({MakeItem("1.png"), MakeItem("2.png"), MakeItem("3.png")}, MakeBasis(5), {UNREADABLE, UNREADABLE});
    m_writer.SetWriteResult("/results/2026-12-27_13-03-26.csv");

    const std::expected<std::filesystem::path, Notice> saved = m_export.Run();

    ASSERT_TRUE(saved.has_value());
    EXPECT_EQ(*saved, "/results/2026-12-27_13-03-26.csv");
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] results_saved file=/results/2026-12-27_13-03-26.csv count=2"));
}

TEST_F(CResultExportTest, shouldReturnAndLogTheNoticeOnceWhenTheFileCannotBeWritten)
{
    Fill({MakeItem("1.png")}, MakeBasis(5), {UNREADABLE});
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});

    const std::expected<std::filesystem::path, Notice> saved = m_export.Run();

    ASSERT_FALSE(saved.has_value());
    const auto* pNotice = std::get_if<ResultNotSaved>(&saved.error());
    ASSERT_NE(pNotice, nullptr);
    EXPECT_EQ(pNotice->folder, "/results");
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([error] result_not_saved folder=/results cause="disk full")"));
}

TEST_F(CResultExportTest, shouldKeepTheListWhenTheFileCannotBeWritten)
{
    Fill({MakeItem("1.png"), MakeItem("2.png")}, MakeBasis(5, "nut"), {OK});
    const size_t callCount = m_observer.GetCalls().size();
    m_writer.SetWriteResult(std::unexpected{StorageFailure{.folder = "/results", .sCause = "disk full"}});

    ASSERT_FALSE(m_export.Run().has_value());

    EXPECT_EQ(m_observer.GetCalls().size(), callCount);
    const std::vector<InspectionItem>& items = m_session.GetItems();
    ASSERT_EQ(items.size(), 2U);
    EXPECT_EQ(items[0].result, OK);
    EXPECT_EQ(items[1].result, std::nullopt);
    m_writer.SetWriteResult("/results/again.csv");
    EXPECT_THAT(SaveRows(), ElementsAre(FieldsAre(1U, "/images/1.png", Verdict::Ok, std::nullopt, 0U, std::nullopt, 5, "nut")));
}

TEST_F(CResultExportTest, shouldNotSaveResultsWhoseBasisIsUnknown)
{
    InspectionItem item = MakeItem("1.png");
    item.result = OK;
    m_session.Append(item);

    EXPECT_THROW(static_cast<void>(m_export.Run()), std::bad_optional_access);

    EXPECT_THAT(m_writer.GetWrites(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}
