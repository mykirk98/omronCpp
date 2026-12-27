#include "Reinspection.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CurrentBasis.h"
#include "FakeImageReader.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "FakeSessionObserver.h"
#include "FakeSettingsRepository.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "Mode.h"
#include "NutImage.h"
#include "NutReference.h"
#include "Progress.h"
#include "ReferenceShelf.h"
#include "SampleReference.h"
#include "Sensitivity.h"
#include "SettingsKeeper.h"
#include "VerdictBasis.h"

using testing::Each;
using testing::ElementsAre;
using testing::IsEmpty;
using testing::SizeIs;
using testing::VariantWith;

// Not in the order of their names. The one without a verdict lies between the others, so that no result can move to another image unnoticed.
static const std::filesystem::path FIRST = "/images/d.png";
static const std::filesystem::path NOT_INSPECTED = "/images/b.png";
static const std::filesystem::path SECOND = "/images/c.png";
static const std::filesystem::path THIRD = "/images/a.png";
static const std::vector<std::filesystem::path> FILES{FIRST, NOT_INSPECTED, SECOND, THIRD};

using Results = std::vector<std::optional<CInspectionResult>>;

namespace
{
/** @brief What one call of the progress callback got. */
struct ProgressCall
{
    size_t done = 0;  ///< Images that were handled
    size_t total = 0; ///< Images to handle

    bool operator==(const ProgressCall&) const = default;
};
} // namespace

/** @brief Give every image of the list a size of its own, so that a result shows which image it belongs to. */
static cv::Size GetSize(size_t index)
{
    return {static_cast<int>(index) + 1, 1};
}

static CInspectionResult WithoutReference(size_t index)
{
    return CInspectionResult::NotJudged(NotJudgedReason::NoReference, GetSize(index));
}

static CInspectionResult WithOtherSize(size_t index)
{
    return CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, GetSize(index));
}

static InspectionItem MakeItem(const std::filesystem::path& file)
{
    return InspectionItem{.file = file, .sName = file.filename().string(), .truth = std::nullopt, .capturedAt = std::nullopt, .result = std::nullopt};
}

/** @brief Draw a nut that is NG at the highest sensitivity and OK at the lowest. */
static cv::Mat DrawSpottedNut()
{
    // About halfway between a spot that is OK at every sensitivity and one that is always NG.
    NutImage nut = DescribeNut();
    nut.stains = {{.center = {155.0, 0.0}, .radius = 1.65}};
    return DrawNutImage(nut);
}

/** @brief A list with three images that were inspected without a reference and one that was not inspected. A reference was made since then. */
class CReinspectionTest : public testing::Test
{
protected:
    CReinspectionTest()
    {
        std::vector<InspectionItem> items;
        for (size_t index = 0; index < FILES.size(); ++index)
        {
            m_reader.SetImage(FILES[index], cv::Mat::zeros(GetSize(index), CV_8UC3));
            items.push_back(MakeItem(FILES[index]));
        }

        m_session.Replace(items);
        static_cast<void>(m_session.BeginRun(m_oldBasis));
        for (const size_t index : {0U, 2U, 3U})
        {
            m_session.SetResult(index, WithoutReference(index));
        }

        m_oldCallCount = m_observer.GetCalls().size();
    }

    void SetUp() override
    {
        ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeSampleReference("너트")).has_value());
    }

    [[nodiscard]] bool Run(const std::stop_token& stopToken = {})
    {
        const ProgressCallback recordProgress = [this](size_t done, size_t total) {
            m_progress.push_back({.done = done, .total = total});
            if (done == m_stopAtDone)
            {
                m_stopSource.request_stop();
            }
        };
        return m_reinspection.Run(recordProgress, stopToken);
    }

    /** @brief Judge again, and request a stop while a file is being read. */
    [[nodiscard]] bool RunAndStopDuring(const std::filesystem::path& file)
    {
        const auto stopDuringFile = [this, &file](const std::filesystem::path& readFile) {
            if (readFile == file)
            {
                m_stopSource.request_stop();
            }
        };
        m_reader.SetOnRead(stopDuringFile);
        const bool bReplaced = Run(m_stopSource.get_token());
        m_reader.SetOnRead(nullptr);
        return bReplaced;
    }

    void SetLevel(int iLevel)
    {
        m_settings.SetSensitivity(CSensitivity::FromLevel(iLevel).value());
    }

    [[nodiscard]] Results GetResults() const
    {
        Results results;
        for (const InspectionItem& item : m_session.GetItems())
        {
            results.push_back(item.result);
        }

        return results;
    }

    void ExpectNothingChanged() const
    {
        EXPECT_EQ(GetResults(), m_oldResults);
        EXPECT_EQ(m_session.GetBasis(), m_oldBasis);
        EXPECT_THAT(m_observer.GetCalls(), SizeIs(m_oldCallCount));
    }

    const VerdictBasis m_oldBasis;
    const Results m_oldResults{WithoutReference(0), std::nullopt, WithoutReference(2), WithoutReference(3)};
    CFakeImageReader m_reader;
    CFakeLogger m_logger;
    CFakeSessionObserver m_observer;
    CInspectionSession m_session{m_observer};
    CFakeReferenceRepository m_referenceRepository;
    CReferenceShelf m_references{m_referenceRepository, m_logger};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    CReinspection m_reinspection{m_session, m_basis, m_reader, m_logger};
    std::vector<ProgressCall> m_progress;
    std::stop_source m_stopSource;
    std::optional<size_t> m_stopAtDone; ///< Progress at which `Run` requests a stop, if any
    size_t m_oldCallCount = 0;
};

TEST_F(CReinspectionTest, shouldJudgeOnlyTheInspectedImagesAgain)
{
    EXPECT_TRUE(Run());

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
    EXPECT_THAT(GetResults(), ElementsAre(WithOtherSize(0), std::nullopt, WithOtherSize(2), WithOtherSize(3)));
    EXPECT_EQ(m_session.GetBasis(), m_basis.Get());
}

TEST_F(CReinspectionTest, shouldJudgeWithTheReferenceAndTheSensitivityOfNow)
{
    m_reader.SetImage(FIRST, DrawSpottedNut());
    m_session.Replace({MakeItem(FIRST)});
    m_session.SetResult(0, WithoutReference(0));
    ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeNutReference()).has_value());

    SetLevel(CSensitivity::HIGHEST);
    EXPECT_TRUE(Run());
    ASSERT_TRUE(m_session.GetItems().front().result.has_value());
    EXPECT_EQ(m_session.GetItems().front().result->GetVerdict(), Verdict::Ng);

    SetLevel(CSensitivity::LOWEST);
    EXPECT_TRUE(Run());
    ASSERT_TRUE(m_session.GetItems().front().result.has_value());
    EXPECT_EQ(m_session.GetItems().front().result->GetVerdict(), Verdict::Ok);
}

TEST_F(CReinspectionTest, shouldReplaceTheVerdictsAtOnceAfterTheLastImage)
{
    std::vector<Results> resultsDuringReads;
    m_reader.SetOnRead([this, &resultsDuringReads](const std::filesystem::path& /*file*/) { resultsDuringReads.push_back(GetResults()); });

    EXPECT_TRUE(Run());

    EXPECT_THAT(resultsDuringReads, testing::AllOf(SizeIs(3), Each(m_oldResults)));
    ASSERT_THAT(m_observer.GetCalls(), SizeIs(m_oldCallCount + 1));
    EXPECT_THAT(m_observer.GetCalls().back(), VariantWith<ListReplacedCall>(testing::_));
}

TEST_F(CReinspectionTest, shouldTellTheProgressAfterEveryImage)
{
    std::vector<size_t> callCountsDuringReads;
    m_reader.SetOnRead([this, &callCountsDuringReads](const std::filesystem::path& /*file*/) { callCountsDuringReads.push_back(m_progress.size()); });

    EXPECT_TRUE(Run());

    EXPECT_THAT(m_progress, ElementsAre(ProgressCall{0, 3}, ProgressCall{1, 3}, ProgressCall{2, 3}, ProgressCall{3, 3}));
    EXPECT_THAT(callCountsDuringReads, ElementsAre(1U, 2U, 3U));
}

TEST_F(CReinspectionTest, shouldKeepTheOldVerdictsWhenStoppedOnTheWay)
{
    EXPECT_FALSE(RunAndStopDuring(SECOND));

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND));
    ExpectNothingChanged();
}

TEST_F(CReinspectionTest, shouldKeepTheOldVerdictsWhenTheStopComesAfterTheLastImage)
{
    m_stopAtDone = 3;

    EXPECT_FALSE(Run(m_stopSource.get_token()));

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
    ExpectNothingChanged();
}

TEST_F(CReinspectionTest, shouldReadNothingWhenStoppedBeforeTheFirstImage)
{
    m_stopSource.request_stop();

    EXPECT_FALSE(Run(m_stopSource.get_token()));

    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
    EXPECT_THAT(m_progress, IsEmpty());
    ExpectNothingChanged();
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reinspection_started image_count=3 sensitivity=5 reference=너트", "[info] reinspection_finished count=0"));
}

TEST_F(CReinspectionTest, shouldChangeNothingWhenNoImageWasInspected)
{
    m_session.Replace({MakeItem(FIRST)});
    const size_t oldCallCount = m_observer.GetCalls().size();

    EXPECT_TRUE(Run());

    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
    // Not even 0 of 0, which looks like the end.
    EXPECT_THAT(m_progress, IsEmpty());
    EXPECT_THAT(m_observer.GetCalls(), SizeIs(oldCallCount));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reinspection_started image_count=0 sensitivity=5 reference=너트", "[info] reinspection_finished count=0"));
}

TEST_F(CReinspectionTest, shouldJudgeEveryImageWithTheBasisThatItStartedWith)
{
    // This mode has no reference at first, so a verdict shows whether the new one was used.
    const CCurrentBasis liveBasis{Mode::Live, m_references, m_settings};
    CReinspection reinspection{m_session, liveBasis, m_reader, m_logger};
    const auto changeBasis = [this](const std::filesystem::path& /*file*/) {
        SetLevel(6);
        ASSERT_TRUE(m_references.Replace(Mode::Live, MakeSampleReference("new")).has_value());
    };
    m_reader.SetOnRead(changeBasis);

    EXPECT_TRUE(reinspection.Run([](size_t /*done*/, size_t /*total*/) {}, {}));

    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), std::nullopt, WithoutReference(2), WithoutReference(3)));
    EXPECT_EQ(m_session.GetBasis(), VerdictBasis{});
}

TEST_F(CReinspectionTest, shouldJudgeEveryImageWithTheSensitivityThatItStartedWith)
{
    // Two images, so that the second one is judged after the change in any case.
    m_reader.SetImage(FIRST, DrawSpottedNut());
    m_reader.SetImage(SECOND, DrawSpottedNut());
    ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeNutReference()).has_value());
    SetLevel(CSensitivity::HIGHEST);
    m_reader.SetOnRead([this](const std::filesystem::path& /*file*/) { SetLevel(CSensitivity::LOWEST); });

    EXPECT_TRUE(Run());

    const Results results = GetResults();
    for (const size_t index : {0U, 2U})
    {
        ASSERT_TRUE(results[index].has_value());
        EXPECT_EQ(results[index]->GetVerdict(), Verdict::Ng) << "image " << index;
    }
}

TEST_F(CReinspectionTest, shouldReadUnreadableImagesAgainAndNotTellAboutDeletedOnes)
{
    m_session.SetResult(0, CInspectionResult::Unreadable());
    m_reader.RemoveImage(SECOND);

    EXPECT_TRUE(Run());

    EXPECT_THAT(GetResults(), ElementsAre(WithOtherSize(0), std::nullopt, CInspectionResult::Unreadable(), WithOtherSize(3)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reinspection_started image_count=3 sensitivity=5 reference=너트", "[info] reinspection_finished count=3"));
}

TEST_F(CReinspectionTest, shouldLogWhatItJudgesWithAndHowManyImagesItJudged)
{
    SetLevel(7);

    EXPECT_FALSE(RunAndStopDuring(FIRST));
    EXPECT_TRUE(Run());

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reinspection_started image_count=3 sensitivity=7 reference=너트",
                                                 "[info] reinspection_finished count=1",
                                                 "[info] reinspection_started image_count=3 sensitivity=7 reference=너트",
                                                 "[info] reinspection_finished count=3"));
}

TEST_F(CReinspectionTest, shouldLogTheEndAndKeepTheOldVerdictsWhenAnExceptionEndsIt)
{
    const auto failAtSecond = [](const std::filesystem::path& file) {
        if (file == SECOND)
        {
            throw std::runtime_error{"unexpected"};
        }
    };
    m_reader.SetOnRead(failAtSecond);

    EXPECT_THROW(static_cast<void>(Run()), std::runtime_error);

    // The image that failed does not count.
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] reinspection_started image_count=3 sensitivity=5 reference=너트", "[info] reinspection_finished count=1"));
    ExpectNothingChanged();
}
