#include "InspectionSession.h"

#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "FakeSessionObserver.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Reference.h"
#include "SampleReference.h"
#include "Sensitivity.h"
#include "Summary.h"
#include "VerdictBasis.h"

using testing::ElementsAre;

static const cv::Size IMAGE_SIZE{700, 700};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult NG = CInspectionResult::Ng(IMAGE_SIZE, {DefectRegion{.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = 12}});
static const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
static const CInspectionResult PART_NOT_FOUND = CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

static InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth)
{
    return InspectionItem{.file = "/images/" + sName, .sName = sName, .truth = truth, .capturedAt = std::nullopt, .result = std::nullopt};
}

/** @brief Make lines without a verdict that are named `0.png`, `1.png` and so on, defective and good in turn. */
static std::vector<InspectionItem> MakeItems(size_t count)
{
    std::vector<InspectionItem> items;
    for (size_t index = 0; index < count; ++index)
    {
        items.push_back(MakeItem(std::format("{}.png", index), index % 2 == 0 ? Truth::Defect : Truth::Good));
    }

    return items;
}

static VerdictBasis MakeBasis(int iLevel, std::shared_ptr<const CReference> pReference = nullptr)
{
    return VerdictBasis{.pReference = std::move(pReference), .sensitivity = CSensitivity::FromLevel(iLevel).value()};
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

static std::string Describe(const std::optional<Rate>& rate)
{
    return rate ? std::format("{}/{}", rate->count, rate->total) : "none";
}

/** @brief Write every value of a summary as text, so that a failed test shows which one is wrong. */
static std::string Describe(const Summary& summary)
{
    return std::format("images {}, inspected {}, ok {}, ng {}, not judged {}, unreadable {}, caught {}, false alarm {}",
                       summary.imageCount, summary.inspectedCount, summary.okCount, summary.ngCount, summary.notJudgedCount, summary.unreadableCount,
                       Describe(summary.caught), Describe(summary.falseAlarm));
}

/** @brief A session with a list of images, and what it told its observer after it got that list. */
class CInspectionSessionTest : public testing::Test
{
protected:
    /** @brief Fill the list and inspect its first images. */
    void Fill(size_t imageCount, const VerdictBasis& basis, const std::vector<CInspectionResult>& results)
    {
        m_session.Replace(MakeItems(imageCount));
        const size_t first = m_session.BeginRun(basis);
        for (size_t index = 0; index < results.size(); ++index)
        {
            m_session.SetResult(first + index, results[index]);
        }

        m_oldCallCount = m_observer.GetCalls().size();
    }

    [[nodiscard]] std::vector<SessionCall> GetNewCalls() const
    {
        std::vector<SessionCall> calls = m_observer.GetCalls();
        calls.erase(calls.begin(), calls.begin() + static_cast<std::ptrdiff_t>(m_oldCallCount));
        return calls;
    }

    CFakeSessionObserver m_observer;
    CInspectionSession m_session{m_observer};
    size_t m_oldCallCount = 0;
};

TEST_F(CInspectionSessionTest, shouldBeginAtTheFirstImageOfANewList)
{
    m_session.Replace(MakeItems(3));

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 0U);
    EXPECT_EQ(m_session.GetBasis(), MakeBasis(5));
}

TEST_F(CInspectionSessionTest, shouldContinueAtTheFirstImageWithoutAVerdict)
{
    Fill(4, MakeBasis(5), {NO_REFERENCE, UNREADABLE});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 2U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(NO_REFERENCE, UNREADABLE, std::nullopt, std::nullopt));
}

TEST_F(CInspectionSessionTest, shouldContinueAtAGapBetweenInspectedImages)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE});
    m_session.SetResult(2, UNREADABLE);

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 1U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(NO_REFERENCE, std::nullopt, UNREADABLE));
}

TEST_F(CInspectionSessionTest, shouldContinueWhenOnlyTheLastImageIsLeft)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE, NO_REFERENCE});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 2U);
}

TEST_F(CInspectionSessionTest, shouldStartOverWhenEveryImageWasInspected)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE, UNREADABLE, NO_REFERENCE});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 0U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt, std::nullopt));
    EXPECT_THAT(GetNames(m_session.GetItems()), ElementsAre("0.png", "1.png", "2.png"));
}

TEST_F(CInspectionSessionTest, shouldReturnTheNumberOfImagesForAnEmptyList)
{
    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 0U);
    EXPECT_EQ(m_session.GetBasis(), MakeBasis(5));
    EXPECT_TRUE(GetNewCalls().empty());
}

TEST_F(CInspectionSessionTest, shouldStartOverWhenTheSensitivityDiffers)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(6)), 0U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt, std::nullopt));
    EXPECT_EQ(m_session.GetBasis(), MakeBasis(6));
}

TEST_F(CInspectionSessionTest, shouldStartOverWhenTheReferenceIsAnotherObject)
{
    const auto pOld = std::make_shared<const CReference>(MakeSampleReference("nut"));
    const auto pNew = std::make_shared<const CReference>(MakeSampleReference("nut"));
    Fill(3, MakeBasis(5, pOld), {OK});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5, pNew)), 0U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt, std::nullopt));
    EXPECT_EQ(m_session.GetBasis(), MakeBasis(5, pNew));
}

TEST_F(CInspectionSessionTest, shouldStartOverWhenThereWasNoReferenceBefore)
{
    const auto pReference = std::make_shared<const CReference>(MakeSampleReference("nut"));
    Fill(3, MakeBasis(5), {NO_REFERENCE});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5, pReference)), 0U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt, std::nullopt));
}

TEST_F(CInspectionSessionTest, shouldContinueWithTheSameReference)
{
    const auto pReference = std::make_shared<const CReference>(MakeSampleReference("nut"));
    Fill(3, MakeBasis(5, pReference), {NG});

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5, pReference)), 1U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(NG, std::nullopt, std::nullopt));
}

TEST_F(CInspectionSessionTest, shouldContinueAfterTheVerdictsWereMadeAgainWithTheNewBasis)
{
    const auto pReference = std::make_shared<const CReference>(MakeSampleReference("nut"));
    Fill(4, MakeBasis(5), {NO_REFERENCE, NO_REFERENCE});

    m_session.ReplaceResults({NG, OK}, MakeBasis(7, pReference));

    EXPECT_EQ(m_session.GetBasis(), MakeBasis(7, pReference));
    EXPECT_EQ(m_session.BeginRun(MakeBasis(7, pReference)), 2U);
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(NG, OK, std::nullopt, std::nullopt));
}

TEST_F(CInspectionSessionTest, shouldStartOverWithTheOldBasisAfterTheVerdictsWereMadeAgain)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE});

    m_session.ReplaceResults({NO_REFERENCE}, MakeBasis(7));

    EXPECT_EQ(m_session.BeginRun(MakeBasis(5)), 0U);
}

TEST_F(CInspectionSessionTest, shouldForgetTheBasisWithANewList)
{
    Fill(3, MakeBasis(5), {NO_REFERENCE});

    m_session.Replace(MakeItems(2));

    EXPECT_FALSE(m_session.GetBasis().has_value());
    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt));
}

TEST_F(CInspectionSessionTest, shouldReplaceTheResultsOfInspectedImagesOnlyAndAtOnce)
{
    Fill(5, MakeBasis(5), {NO_REFERENCE, UNREADABLE});
    m_session.SetResult(3, NO_REFERENCE);
    const size_t callCount = GetNewCalls().size();

    m_session.ReplaceResults({NG, OK, PART_NOT_FOUND}, MakeBasis(7));

    const auto hasNewResults = ElementsAre(NG, OK, std::nullopt, PART_NOT_FOUND, std::nullopt);
    EXPECT_THAT(GetResults(m_session.GetItems()), hasNewResults);
    const std::vector<SessionCall> calls = GetNewCalls();
    ASSERT_EQ(calls.size(), callCount + 1);
    const auto& call = std::get<ListReplacedCall>(calls.back());
    EXPECT_THAT(GetResults(call.items), hasNewResults);
    EXPECT_EQ(Describe(call.summary), "images 5, inspected 3, ok 1, ng 1, not judged 1, unreadable 0, caught 1/1, false alarm 0/2");
}

TEST_F(CInspectionSessionTest, shouldKeepEverythingWhenTheNumberOfNewResultsIsWrong)
{
    Fill(4, MakeBasis(5), {NO_REFERENCE, UNREADABLE});

    EXPECT_THROW(m_session.ReplaceResults({OK}, MakeBasis(7)), std::invalid_argument);
    EXPECT_THROW(m_session.ReplaceResults({OK, OK, OK}, MakeBasis(7)), std::invalid_argument);

    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(NO_REFERENCE, UNREADABLE, std::nullopt, std::nullopt));
    EXPECT_EQ(m_session.GetBasis(), MakeBasis(5));
    EXPECT_TRUE(GetNewCalls().empty());
}

TEST_F(CInspectionSessionTest, shouldTellTheObserverAboutANewList)
{
    m_session.Replace(MakeItems(2));

    const std::vector<SessionCall> calls = GetNewCalls();
    ASSERT_EQ(calls.size(), 1U);
    const auto& call = std::get<ListReplacedCall>(calls.front());
    EXPECT_THAT(GetNames(call.items), ElementsAre("0.png", "1.png"));
    EXPECT_EQ(Describe(call.summary), "images 2, inspected 0, ok 0, ng 0, not judged 0, unreadable 0, caught none, false alarm none");
}

TEST_F(CInspectionSessionTest, shouldTellTheObserverAboutEveryResult)
{
    Fill(3, MakeBasis(5), {});

    m_session.SetResult(0, NG);
    m_session.SetResult(1, OK);

    const std::vector<SessionCall> calls = GetNewCalls();
    ASSERT_EQ(calls.size(), 2U);
    const auto& first = std::get<ItemJudgedCall>(calls[0]);
    EXPECT_EQ(first.index, 0U);
    EXPECT_EQ(first.result, NG);
    EXPECT_EQ(Describe(first.summary), "images 3, inspected 1, ok 0, ng 1, not judged 0, unreadable 0, caught 1/1, false alarm none");
    const auto& second = std::get<ItemJudgedCall>(calls[1]);
    EXPECT_EQ(second.index, 1U);
    EXPECT_EQ(second.result, OK);
    EXPECT_EQ(Describe(second.summary), "images 3, inspected 2, ok 1, ng 1, not judged 0, unreadable 0, caught 1/1, false alarm 0/1");
}

TEST_F(CInspectionSessionTest, shouldTellTheObserverAboutAnAppendedLine)
{
    Fill(1, MakeBasis(5), {});
    InspectionItem item = MakeItem("captured.bmp", std::nullopt);
    item.result = NG;

    m_session.Append(item);

    EXPECT_THAT(GetNames(m_session.GetItems()), ElementsAre("0.png", "captured.bmp"));
    const std::vector<SessionCall> calls = GetNewCalls();
    ASSERT_EQ(calls.size(), 1U);
    const auto& call = std::get<ItemAppendedCall>(calls.front());
    EXPECT_EQ(call.item.sName, "captured.bmp");
    EXPECT_EQ(call.item.result, NG);
    EXPECT_EQ(Describe(call.summary), "images 2, inspected 1, ok 0, ng 1, not judged 0, unreadable 0, caught none, false alarm none");
}

TEST_F(CInspectionSessionTest, shouldTellTheObserverWhenTheVerdictsAreRemoved)
{
    Fill(2, MakeBasis(5), {NO_REFERENCE});

    static_cast<void>(m_session.BeginRun(MakeBasis(6)));

    const std::vector<SessionCall> calls = GetNewCalls();
    ASSERT_EQ(calls.size(), 1U);
    const auto& call = std::get<ListReplacedCall>(calls.front());
    EXPECT_THAT(GetResults(call.items), ElementsAre(std::nullopt, std::nullopt));
    EXPECT_EQ(Describe(call.summary), "images 2, inspected 0, ok 0, ng 0, not judged 0, unreadable 0, caught none, false alarm none");
}

TEST_F(CInspectionSessionTest, shouldNotTellTheObserverWhenBeginningChangesNoLine)
{
    Fill(3, MakeBasis(5), {});
    static_cast<void>(m_session.BeginRun(MakeBasis(6)));
    m_session.SetResult(0, UNREADABLE);
    const size_t callCount = GetNewCalls().size();

    static_cast<void>(m_session.BeginRun(MakeBasis(6)));

    EXPECT_EQ(callCount, 1U);
    EXPECT_EQ(GetNewCalls().size(), callCount);
}

TEST_F(CInspectionSessionTest, shouldRejectAResultForAPositionOutsideTheList)
{
    Fill(2, MakeBasis(5), {});

    EXPECT_THROW(m_session.SetResult(2, OK), std::out_of_range);

    EXPECT_THAT(GetResults(m_session.GetItems()), ElementsAre(std::nullopt, std::nullopt));
    EXPECT_TRUE(GetNewCalls().empty());
}

/** @brief Do one of the things that change a list, with values that are picked at random. */
static void ChangeAtRandom(CInspectionSession& session, std::mt19937& random)
{
    const auto pick = [&random](size_t count) { return std::uniform_int_distribution<size_t>{0, count - 1}(random); };
    const std::vector<CInspectionResult> results{OK, NG, NO_REFERENCE, PART_NOT_FOUND, UNREADABLE};
    const size_t action = pick(20);
    if (action == 0)
    {
        session.Replace(MakeItems(pick(12)));
    }
    else if (action == 1)
    {
        static_cast<void>(session.BeginRun(MakeBasis(5)));
    }
    else if (action == 2)
    {
        std::vector<CInspectionResult> newResults;
        for (size_t count = session.GetSummary().inspectedCount; count > 0; --count)
        {
            newResults.push_back(results[pick(results.size())]);
        }
        session.ReplaceResults(std::move(newResults), MakeBasis(5));
    }
    else if (action < 6 || session.GetItems().empty())
    {
        InspectionItem item = MakeItem("captured.bmp", std::nullopt);
        item.result = results[pick(results.size())];
        session.Append(std::move(item));
    }
    else
    {
        session.SetResult(pick(session.GetItems().size()), results[pick(results.size())]);
    }
}

TEST_F(CInspectionSessionTest, shouldAlwaysKnowTheSummaryOfTheWholeList)
{
    // The observer has at least one call from here on, whatever the first change is.
    m_session.Replace(MakeItems(3));
    std::mt19937 random{1};
    for (int iChange = 1; iChange <= 400; ++iChange)
    {
        ChangeAtRandom(m_session, random);

        const std::string sExpected = Describe(Summarize(m_session.GetItems()));
        ASSERT_EQ(Describe(m_session.GetSummary()), sExpected) << "after change " << iChange;
        const SessionCall call = m_observer.GetCalls().back();
        const Summary toldSummary = std::visit([](const auto& anyCall) { return anyCall.summary; }, call);
        ASSERT_EQ(Describe(toldSummary), sExpected) << "after change " << iChange;
    }
}

TEST_F(CInspectionSessionTest, shouldJudgeALongListWithoutCountingItAgainForEveryImage)
{
    // Counting the whole list for every image would go beyond the time limit of a test.
    const size_t imageCount = 100'000;
    m_session.Replace(MakeItems(imageCount));

    for (size_t index = m_session.BeginRun(MakeBasis(5)); index < imageCount; ++index)
    {
        m_session.SetResult(index, index % 4 == 0 ? NG : OK);
    }

    EXPECT_EQ(Describe(m_session.GetSummary()), "images 100000, inspected 100000, ok 75000, ng 25000, not judged 0, unreadable 0, caught 25000/50000, false alarm 0/50000");
    EXPECT_EQ(m_observer.GetCalls().size(), imageCount + 1);
}
