#include "DatasetInspection.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <variant>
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
#include "Notice.h"
#include "NutImage.h"
#include "NutReference.h"
#include "ReferenceShelf.h"
#include "SampleReference.h"
#include "Sensitivity.h"
#include "SettingsKeeper.h"
#include "VerdictBasis.h"

using testing::AllOf;
using testing::Each;
using testing::ElementsAre;
using testing::Field;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Not;
using testing::Optional;
using testing::Property;
using testing::VariantWith;

// Not in the order of their names, so an inspection that sorts them is found out.
static const std::filesystem::path FIRST = "/images/b.png";
static const std::filesystem::path SECOND = "/images/c.png";
static const std::filesystem::path THIRD = "/images/a.png";
static const std::vector<std::filesystem::path> FILES{FIRST, SECOND, THIRD};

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

static testing::Matcher<const std::optional<Notice>&> IsImagesUnreadable(size_t unreadableCount, size_t inspectedCount)
{
    return Optional(VariantWith<ImagesUnreadable>(AllOf(Field(&ImagesUnreadable::unreadableCount, unreadableCount), Field(&ImagesUnreadable::inspectedCount, inspectedCount))));
}

/** @brief A program in the dataset mode with three images in its list and no reference. */
class CDatasetInspectionTest : public testing::Test
{
protected:
    CDatasetInspectionTest()
    {
        std::vector<InspectionItem> items;
        for (size_t index = 0; index < FILES.size(); ++index)
        {
            m_reader.SetImage(FILES[index], cv::Mat::zeros(GetSize(index), CV_8UC3));
            items.push_back(MakeItem(FILES[index]));
        }

        m_session.Replace(items);
    }

    /** @brief Inspect, and request a stop while a file is being read. */
    InspectionOutcome RunAndStopDuring(const std::filesystem::path& file)
    {
        std::stop_source stopSource;
        const auto stopDuringFile = [&stopSource, &file](const std::filesystem::path& readFile) {
            if (readFile == file)
            {
                stopSource.request_stop();
            }
        };
        m_reader.SetOnRead(stopDuringFile);
        const InspectionOutcome outcome = m_inspection.Run(stopSource.get_token());
        m_reader.SetOnRead(nullptr);
        return outcome;
    }

    void SetLevel(int iLevel)
    {
        m_settings.SetSensitivity(CSensitivity::FromLevel(iLevel).value());
    }

    /**
     * @brief Fill the list with two images of a nut that is OK at the lowest sensitivity and NG at the highest one, and use a reference that fits the nut.
     * @return Size of both images.
     */
    cv::Size UseFaintlyStainedNut()
    {
        // About halfway between a spot that is OK at every sensitivity and one that is always NG.
        NutImage nut = DescribeNut();
        nut.stains = {{.center = {155.0, 0.0}, .radius = 1.65}};
        const cv::Mat image = DrawNutImage(nut);
        m_reader.SetImage(FIRST, image);
        m_reader.SetImage(SECOND, image);
        m_session.Replace({MakeItem(FIRST), MakeItem(SECOND)});
        EXPECT_TRUE(m_references.Replace(Mode::Dataset, MakeNutReference()).has_value());
        return image.size();
    }

    [[nodiscard]] std::vector<std::optional<CInspectionResult>> GetResults() const
    {
        std::vector<std::optional<CInspectionResult>> results;
        for (const InspectionItem& item : m_session.GetItems())
        {
            results.push_back(item.result);
        }

        return results;
    }

    CFakeImageReader m_reader;
    CFakeLogger m_logger;
    CFakeSessionObserver m_observer;
    CInspectionSession m_session{m_observer};
    CFakeReferenceRepository m_referenceRepository;
    CReferenceShelf m_references{m_referenceRepository, m_logger};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    const CCurrentBasis m_basis{Mode::Dataset, m_references, m_settings};
    CDatasetInspection m_inspection{m_session, m_basis, m_reader, m_logger};
};

TEST_F(CDatasetInspectionTest, shouldInspectEveryImageInTheOrderOfTheListEvenWithoutAReference)
{
    const InspectionOutcome outcome = m_inspection.Run({});

    EXPECT_TRUE(outcome.bCompleted);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1), WithoutReference(2)));
}

TEST_F(CDatasetInspectionTest, shouldShowTheVerdictOfAnImageBeforeItReadsTheNextOne)
{
    std::vector<size_t> judgedCounts;
    m_reader.SetOnRead([this, &judgedCounts](const std::filesystem::path& /*file*/) { judgedCounts.push_back(m_session.GetSummary().inspectedCount); });

    static_cast<void>(m_inspection.Run({}));

    EXPECT_THAT(judgedCounts, ElementsAre(0U, 1U, 2U));
    // The first call is the list that the test filled.
    const auto isJudged = [](size_t index) { return VariantWith<ItemJudgedCall>(AllOf(Field(&ItemJudgedCall::index, index), Field(&ItemJudgedCall::result, WithoutReference(index)))); };
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(VariantWith<ListReplacedCall>(testing::_), isJudged(0), isJudged(1), isJudged(2)));
}

TEST_F(CDatasetInspectionTest, shouldJudgeWithTheReferenceAndTheSensitivityOfNow)
{
    const CInspectionResult ok = CInspectionResult::Ok(UseFaintlyStainedNut());
    const auto isNg = Optional(Property(&CInspectionResult::GetVerdict, Verdict::Ng));

    SetLevel(CSensitivity::HIGHEST);
    static_cast<void>(m_inspection.Run({}));
    EXPECT_THAT(GetResults(), ElementsAre(isNg, isNg));

    SetLevel(CSensitivity::LOWEST);
    static_cast<void>(m_inspection.Run({}));
    EXPECT_THAT(GetResults(), ElementsAre(ok, ok));
}

TEST_F(CDatasetInspectionTest, shouldUseOnlyTheReferenceOfItsOwnMode)
{
    ASSERT_TRUE(m_references.Replace(Mode::Live, MakeSampleReference("live")).has_value());

    static_cast<void>(m_inspection.Run({}));

    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1), WithoutReference(2)));
    const CCurrentBasis liveBasis{Mode::Live, m_references, m_settings};
    EXPECT_EQ(liveBasis.Get(), (VerdictBasis{.pReference = m_references.Get(Mode::Live), .sensitivity = {}}));
}

TEST_F(CDatasetInspectionTest, shouldFinishTheImageInProgressAfterAStop)
{
    const InspectionOutcome outcome = RunAndStopDuring(SECOND);

    EXPECT_FALSE(outcome.bCompleted);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1), std::nullopt));
}

TEST_F(CDatasetInspectionTest, shouldCompleteTheListWhenTheStopComesDuringTheLastImage)
{
    m_reader.RemoveImage(FIRST);

    const InspectionOutcome outcome = RunAndStopDuring(THIRD);

    EXPECT_TRUE(outcome.bCompleted);
    EXPECT_THAT(outcome.notice, IsImagesUnreadable(1, 2));
}

TEST_F(CDatasetInspectionTest, shouldChangeNothingWhenStoppedBeforeTheFirstImage)
{
    ASSERT_TRUE(m_inspection.Run({}).bCompleted);
    const size_t oldCallCount = m_observer.GetCalls().size();
    std::stop_source stopSource;
    stopSource.request_stop();

    const InspectionOutcome outcome = m_inspection.Run(stopSource.get_token());

    EXPECT_FALSE(outcome.bCompleted);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
    // Without the stop the inspection would start over and remove these.
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1), WithoutReference(2)));
    EXPECT_EQ(m_observer.GetCalls().size(), oldCallCount);
}

TEST_F(CDatasetInspectionTest, shouldGoOnWhereItWasStopped)
{
    ASSERT_FALSE(RunAndStopDuring(FIRST).bCompleted);
    ASSERT_FALSE(RunAndStopDuring(SECOND).bCompleted);

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1), WithoutReference(2)));
}

TEST_F(CDatasetInspectionTest, shouldStartOverWhenTheSensitivityChangedAfterAStop)
{
    ASSERT_FALSE(RunAndStopDuring(FIRST).bCompleted);
    SetLevel(6);

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, FIRST, SECOND, THIRD));
    EXPECT_EQ(m_session.GetBasis(), (VerdictBasis{.pReference = nullptr, .sensitivity = CSensitivity::FromLevel(6).value()}));
}

TEST_F(CDatasetInspectionTest, shouldGoOnWhenTheVerdictsWereAlreadyMadeAgainWithTheNewSensitivity)
{
    ASSERT_FALSE(RunAndStopDuring(FIRST).bCompleted);
    SetLevel(6);
    m_session.ReplaceResults({WithoutReference(0)}, m_basis.Get());

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD));
}

TEST_F(CDatasetInspectionTest, shouldStartOverWhenTheReferenceChangedAfterAStop)
{
    ASSERT_FALSE(RunAndStopDuring(FIRST).bCompleted);
    ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeSampleReference("new")).has_value());

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, FIRST, SECOND, THIRD));
    EXPECT_THAT(GetResults(), ElementsAre(WithOtherSize(0), WithOtherSize(1), WithOtherSize(2)));
}

TEST_F(CDatasetInspectionTest, shouldStartOverWhenEveryImageWasInspected)
{
    ASSERT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, THIRD, FIRST, SECOND, THIRD));
}

TEST_F(CDatasetInspectionTest, shouldJudgeEveryImageWithTheBasisThatItStartedWith)
{
    const CInspectionResult ok = CInspectionResult::Ok(UseFaintlyStainedNut());
    SetLevel(CSensitivity::LOWEST);
    const VerdictBasis firstBasis = m_basis.Get();
    // The nut would be NG with the new sensitivity, and not be found with the new reference.
    const auto changeBasis = [this](const std::filesystem::path& /*file*/) {
        SetLevel(CSensitivity::HIGHEST);
        ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeSampleReference("new")).has_value());
    };
    m_reader.SetOnRead(changeBasis);

    EXPECT_TRUE(m_inspection.Run({}).bCompleted);

    EXPECT_THAT(GetResults(), ElementsAre(ok, ok));
    EXPECT_EQ(m_session.GetBasis(), firstBasis);
}

TEST_F(CDatasetInspectionTest, shouldGoOnAfterADeletedImageAndTellAboutItAtTheEnd)
{
    m_reader.RemoveImage(SECOND);

    const InspectionOutcome outcome = m_inspection.Run({});

    EXPECT_TRUE(outcome.bCompleted);
    EXPECT_THAT(outcome.notice, IsImagesUnreadable(1, 2));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), CInspectionResult::Unreadable(), WithoutReference(2)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] inspection_started image_count=3 sensitivity=5 reference="")",
                                                 R"([warning] images_unreadable unreadable_count=1 inspected_count=2 cause="missing or broken files, the first is /images/c.png")",
                                                 "[info] inspection_finished count=3"));
}

TEST_F(CDatasetInspectionTest, shouldTellAboutTheUnreadableImagesOfTheWholeListOnlyWhenItIsCompleted)
{
    m_reader.RemoveImage(FIRST);
    m_reader.RemoveImage(THIRD);

    EXPECT_FALSE(RunAndStopDuring(SECOND).notice.has_value());
    EXPECT_THAT(m_logger.GetLines(), Each(Not(HasSubstr("images_unreadable"))));

    EXPECT_THAT(m_inspection.Run({}).notice, IsImagesUnreadable(2, 1));
    EXPECT_THAT(m_logger.GetLines(), testing::Contains(R"([warning] images_unreadable unreadable_count=2 inspected_count=1 cause="missing or broken files, the first is /images/b.png")").Times(1));
}

TEST_F(CDatasetInspectionTest, shouldLogWhatItJudgesWithAndHowManyImagesItInspected)
{
    ASSERT_TRUE(m_references.Replace(Mode::Dataset, MakeSampleReference("너트")).has_value());
    SetLevel(7);

    static_cast<void>(RunAndStopDuring(FIRST));
    static_cast<void>(m_inspection.Run({}));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] inspection_started image_count=3 sensitivity=7 reference=너트",
                                                 "[info] inspection_finished count=1",
                                                 "[info] inspection_started image_count=3 sensitivity=7 reference=너트",
                                                 "[info] inspection_finished count=2"));
}

TEST_F(CDatasetInspectionTest, shouldLogTheEndEvenWhenStoppedBeforeTheFirstImage)
{
    std::stop_source stopSource;
    stopSource.request_stop();

    static_cast<void>(m_inspection.Run(stopSource.get_token()));

    EXPECT_THAT(m_reader.GetReadFiles(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] inspection_started image_count=3 sensitivity=5 reference="")", "[info] inspection_finished count=0"));
}

TEST_F(CDatasetInspectionTest, shouldLogTheEndAndKeepTheVerdictsWhenAnExceptionEndsIt)
{
    const auto failAtSecond = [](const std::filesystem::path& file) {
        if (file == SECOND)
        {
            throw std::runtime_error{"unexpected"};
        }
    };
    m_reader.SetOnRead(failAtSecond);

    EXPECT_THROW(static_cast<void>(m_inspection.Run({})), std::runtime_error);

    // The image that failed does not count.
    EXPECT_EQ(m_logger.GetLines().back(), "[info] inspection_finished count=1");
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), std::nullopt, std::nullopt));
    m_reader.SetOnRead(nullptr);
    EXPECT_TRUE(m_inspection.Run({}).bCompleted);
    EXPECT_THAT(m_reader.GetReadFiles(), ElementsAre(FIRST, SECOND, SECOND, THIRD));
}
