#include "SelectionViewModel.h"

#include <cstddef>
#include <format>
#include <latch>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMetaProperty>
#include <QObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QString>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "ImageProvider.h"
#include "InspectionItem.h"
#include "InspectionListModel.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LocalTime.h"
#include "SampleItems.h"
#include "ScreenTestTools.h"
#include "Sensitivity.h"
#include "VerdictBasis.h"

using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::SizeIs;

static const cv::Size IMAGE_SIZE{4096, 3000};
static const CInspectionResult OK = CInspectionResult::Ok(IMAGE_SIZE);
static const CInspectionResult NO_REFERENCE = CInspectionResult::NotJudged(NotJudgedReason::NoReference, IMAGE_SIZE);
static const CInspectionResult SIZE_DIFFERS = CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, IMAGE_SIZE);
static const CInspectionResult PART_NOT_FOUND = CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, IMAGE_SIZE);
static const CInspectionResult UNREADABLE = CInspectionResult::Unreadable();

/** @brief Make an NG result with one defect region for each area. */
static CInspectionResult MakeNg(const std::vector<int>& areas)
{
    std::vector<DefectRegion> regions;
    for (const int iArea : areas)
    {
        regions.push_back({.outline = {{0.0F, 0.0F}, {5.0F, 0.0F}, {0.0F, 5.0F}}, .iArea = iArea});
    }

    return CInspectionResult::Ng(IMAGE_SIZE, std::move(regions));
}

static const CInspectionResult NG = MakeNg({12});

/** @brief Write which image is shown and its verdict in words. */
static std::string GetShown(const CSelectionViewModel& viewModel)
{
    return std::format("{} {} {}", viewModel.GetIndex(), viewModel.GetCaption().toStdString(), viewModel.GetVerdictText().toStdString());
}

/**
 * @brief A selection from a list that a session changes, and what the selection told so far.
 */
class CSelectionViewModelTest : public testing::Test
{
protected:
    CSelectionViewModelTest()
    {
        QObject::connect(&m_viewModel, &CSelectionViewModel::Changed, [this] { m_changes.push_back(GetShown(m_viewModel)); });
    }

    /** @brief Give the session another list, and let it appear. */
    void Replace(std::vector<InspectionItem> items)
    {
        m_session.Replace(std::move(items));
        QCoreApplication::processEvents();
    }

    /** @brief Give an image of the list its result, and let it appear. */
    void Judge(size_t index, const CInspectionResult& result)
    {
        m_session.SetResult(index, result);
        QCoreApplication::processEvents();
    }

    /** @brief Give every inspected image a new result at once, and let them appear. */
    void Reinspect(std::vector<CInspectionResult> results)
    {
        m_session.ReplaceResults(std::move(results), m_basis);
        QCoreApplication::processEvents();
    }

    /** @brief Do what the button for the start does to the list and to the selection. */
    void Start()
    {
        m_viewModel.FollowLatest();
        static_cast<void>(m_session.BeginRun(m_basis));
        QCoreApplication::processEvents();
    }

    /** @brief Take what the selection told since the last call. */
    std::vector<std::string> TakeChanges()
    {
        return std::exchange(m_changes, {});
    }

    const VerdictBasis m_basis{.pReference = nullptr, .sensitivity = CSensitivity{}};
    CInspectionListModel m_list;
    CInspectionSession m_session{m_list};
    CSelectionViewModel m_viewModel{m_list};

private:
    std::vector<std::string> m_changes;
};

TEST_F(CSelectionViewModelTest, shouldShowNoImageBeforeOneIsInspected)
{
    Replace({MakeItem("a.png"), MakeItem("b.png")});

    EXPECT_EQ(m_viewModel.GetIndex(), -1);
    EXPECT_EQ(m_viewModel.GetSource(), QUrl{});
    EXPECT_EQ(m_viewModel.GetCaption(), QString{});
    EXPECT_EQ(m_viewModel.GetImageWidth(), 0);
    EXPECT_EQ(m_viewModel.GetImageHeight(), 0);
    EXPECT_EQ(m_viewModel.GetVerdictKind(), QString{});
    EXPECT_EQ(m_viewModel.GetVerdictText().toStdString(), "—");
    EXPECT_EQ(m_viewModel.GetDetailText().toStdString(), "아직 검사하지 않았습니다");
    EXPECT_FALSE(m_viewModel.HasNoReference());
    EXPECT_THAT(m_viewModel.GetRegions(), IsEmpty());
    EXPECT_THAT(m_viewModel.GetListedRegions(), IsEmpty());
    EXPECT_EQ(m_viewModel.GetMoreRegionsText(), QString{});
    EXPECT_EQ(m_viewModel.GetTruthText(), QString{});
    EXPECT_EQ(m_viewModel.GetMatchText(), QString{});
    EXPECT_EQ(m_viewModel.GetMatchKind(), QString{});
    EXPECT_THAT(TakeChanges(), IsEmpty());
}

TEST_F(CSelectionViewModelTest, shouldFollowTheImageThatWasJustInspected)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});

    Judge(0, OK);
    Judge(1, NG);

    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK", "1 b.png NG"));
}

TEST_F(CSelectionViewModelTest, shouldShowACapturedImageOnceItIsInspected)
{
    Replace({});

    m_session.Append(MakeItem("1.bmp", std::nullopt, OK));
    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), ElementsAre("0 1.bmp OK"));

    m_session.Append(MakeItem("2.bmp"));
    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Judge(1, NG);
    EXPECT_THAT(TakeChanges(), ElementsAre("1 2.bmp NG"));
}

TEST_F(CSelectionViewModelTest, shouldNameTheCameraAndTheTimeOfACapturedImage)
{
    const LocalTime capturedAt{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 9, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540};

    // The folder of the capture is a minute older than the image.
    m_session.Append({.file = "/captures/2026-12-27_09-02-26/MODEL-12 (SERIAL2)/SERIAL2-3.bmp", .sName = "SERIAL2-3.bmp", .truth = std::nullopt, .capturedAt = capturedAt, .result = OK});
    QCoreApplication::processEvents();

    EXPECT_EQ(m_viewModel.GetCaption().toStdString(), "MODEL-12 (SERIAL2) · SERIAL2-3.bmp · 09:03:26");
}

TEST_F(CSelectionViewModelTest, shouldGoStraightToTheNewestOfManyInspectedImages)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png"), MakeItem("d.png")});

    m_session.SetResult(0, OK);
    m_session.SetResult(1, OK);
    m_session.SetResult(2, NG);
    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), ElementsAre("2 c.png NG"));

    // The newest one need not be the last of the list.
    m_session.SetResult(3, OK);
    m_session.SetResult(1, NG);
    QCoreApplication::processEvents();
    EXPECT_EQ(GetShown(m_viewModel), "1 b.png NG");
}

TEST_F(CSelectionViewModelTest, shouldGoToTheNewestInspectedOneOfManyCapturedImages)
{
    Replace({});

    m_session.Append(MakeItem("1.bmp", std::nullopt, OK));
    m_session.Append(MakeItem("2.bmp", std::nullopt, NG));
    m_session.Append(MakeItem("3.bmp"));
    m_session.Append(MakeItem("4.bmp"));
    QCoreApplication::processEvents();

    EXPECT_THAT(TakeChanges(), ElementsAre("1 2.bmp NG"));
}

TEST_F(CSelectionViewModelTest, shouldTellTheNewVerdictOfTheSelectedImageWhereverItIsAmongMany)
{
    const std::vector<InspectionItem> items{MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png"), MakeItem("d.png"), MakeItem("e.png")};
    std::vector<std::string> shown;
    for (int iSelected = 0; iSelected < 5; ++iSelected)
    {
        Replace({});
        Replace(items);
        m_viewModel.Select(iSelected);
        TakeChanges();

        m_session.SetResult(1, OK);
        m_session.SetResult(2, NG);
        m_session.SetResult(3, UNREADABLE);
        QCoreApplication::processEvents();

        const std::vector<std::string> changes = TakeChanges();
        shown.insert(shown.end(), changes.begin(), changes.end());
    }

    // The first and the last image of the list got no verdict.
    EXPECT_THAT(shown, ElementsAre("1 b.png OK", "2 c.png NG", "3 d.png 읽지 못함"));
}

TEST_F(CSelectionViewModelTest, shouldStayOnTheSelectedImageUntilTheNextStart)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png"), MakeItem("d.png")});
    Start();
    Judge(0, OK);
    Judge(1, NG);

    m_viewModel.Select(0);
    Judge(2, OK);
    m_session.Append(MakeItem("e.png", std::nullopt, NG));
    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK", "1 b.png NG", "0 a.png OK"));

    // The start alone shows nothing new, because nothing was inspected yet.
    Start();
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Judge(3, NG);
    EXPECT_THAT(TakeChanges(), ElementsAre("3 d.png NG"));
}

TEST_F(CSelectionViewModelTest, shouldStayOnTheShownImageWhenAPersonSelectsIt)
{
    Replace({MakeItem("a.png"), MakeItem("b.png")});
    Judge(0, OK);
    TakeChanges();

    m_viewModel.Select(0);
    Judge(1, NG);

    EXPECT_THAT(TakeChanges(), IsEmpty());
    EXPECT_EQ(GetShown(m_viewModel), "0 a.png OK");
}

TEST_F(CSelectionViewModelTest, shouldTellANewVerdictOnlyOfTheSelectedImage)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    m_viewModel.Select(1);
    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png —"));

    Judge(0, OK);
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Judge(1, NG);
    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png NG"));

    Judge(1, NG);
    Judge(2, OK);
    EXPECT_THAT(TakeChanges(), IsEmpty());
}

TEST_F(CSelectionViewModelTest, shouldKeepTheImageAndShowItsNewVerdictAfterAReinspection)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    Judge(0, OK);
    Judge(1, OK);
    TakeChanges();

    // While the last inspected image is followed.
    Reinspect({OK, NG});
    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png NG"));

    m_viewModel.Select(0);
    Reinspect({NG, OK});
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK", "0 a.png NG"));

    // Other images can change without the selected one.
    Reinspect({NG, NG});
    EXPECT_THAT(TakeChanges(), IsEmpty());

    // An image without a result keeps having none.
    m_viewModel.Select(2);
    Reinspect({OK, OK});
    EXPECT_THAT(TakeChanges(), ElementsAre("2 c.png —"));
}

TEST_F(CSelectionViewModelTest, shouldNotMoveToAnotherImageWhenAReinspectionFollowsAStartThatInspectedNothing)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    Start();
    Judge(0, OK);
    Judge(1, OK);
    m_viewModel.Select(0);
    Start();
    TakeChanges();

    Reinspect({NG, OK});
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png NG"));

    m_viewModel.Select(2);
    Start();
    Reinspect({OK, OK});
    EXPECT_THAT(TakeChanges(), ElementsAre("2 c.png —"));
}

TEST_F(CSelectionViewModelTest, shouldBeginAgainWhenANewInspectionClearsTheVerdicts)
{
    Replace({MakeItem("a.png"), MakeItem("b.png")});
    Start();
    Judge(0, OK);
    Judge(1, NG);
    TakeChanges();

    // Every image was inspected, so this start clears the verdicts.
    Start();
    EXPECT_THAT(TakeChanges(), ElementsAre("-1  —"));

    Judge(0, OK);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK"));
}

TEST_F(CSelectionViewModelTest, shouldKeepAnImageThatIsSelectedRightAfterTheStart)
{
    Replace({MakeItem("a.png"), MakeItem("b.png")});
    Start();
    Judge(0, OK);
    Judge(1, NG);
    TakeChanges();

    // The verdicts disappear only after the person selected the image.
    m_viewModel.FollowLatest();
    m_viewModel.Select(1);
    static_cast<void>(m_session.BeginRun(m_basis));
    QCoreApplication::processEvents();
    Judge(0, OK);

    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png —"));
}

TEST_F(CSelectionViewModelTest, shouldShowNoImageWhenTheImagesOfAnotherFolderReplaceIt)
{
    InspectionItem sameName = MakeItem("a.png");
    sameName.file = "/other/a.png";
    Replace({MakeItem("a.png"), MakeItem("b.png")});
    Judge(0, OK);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK"));

    // While the last inspected image is followed.
    Replace({sameName, MakeItem("b.png")});
    EXPECT_THAT(TakeChanges(), ElementsAre("-1  —"));

    // The same name in the same place is still another image.
    m_viewModel.Select(0);
    Replace({MakeItem("a.png"), MakeItem("b.png")});
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png —", "-1  —"));

    m_viewModel.Select(1);
    Replace({MakeItem("a.png")});
    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png —", "-1  —"));

    // Nothing was shown before, so nothing changes.
    Replace({MakeItem("c.png")});
    EXPECT_THAT(TakeChanges(), IsEmpty());
}

TEST_F(CSelectionViewModelTest, shouldFollowAgainWhenTheSelectedImageDisappears)
{
    Replace({MakeItem("old/1.bmp", std::nullopt, OK), MakeItem("old/2.bmp", std::nullopt, OK)});

    // A person selects an old image while the camera connects, and only then a new capture empties the list.
    m_viewModel.FollowLatest();
    m_viewModel.Select(0);
    Replace({});
    TakeChanges();

    m_session.Append(MakeItem("new/1.bmp", std::nullopt, OK));
    m_session.Append(MakeItem("new/2.bmp", std::nullopt, NG));
    QCoreApplication::processEvents();

    EXPECT_THAT(TakeChanges(), ElementsAre("1 new/2.bmp NG"));
}

TEST_F(CSelectionViewModelTest, shouldIgnoreAPositionOutsideTheList)
{
    m_viewModel.Select(0);
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Replace({MakeItem("a.png"), MakeItem("b.png")});
    m_viewModel.Select(-1);
    m_viewModel.Select(2);
    EXPECT_THAT(TakeChanges(), IsEmpty());

    // It did not count as a selection either.
    Judge(0, OK);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK"));
}

TEST_F(CSelectionViewModelTest, shouldShowTheLastInspectedImageOfAnotherList)
{
    CInspectionListModel liveList;
    CInspectionSession liveSession{liveList};
    liveSession.Replace({MakeItem("1.bmp", std::nullopt, OK), MakeItem("2.bmp", std::nullopt, NG), MakeItem("3.bmp")});
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    Judge(0, OK);
    Judge(1, OK);
    m_viewModel.Select(0);
    TakeChanges();

    m_viewModel.SetList(&liveList);
    EXPECT_THAT(TakeChanges(), ElementsAre("1 2.bmp NG"));

    // It follows the new list, and no longer the old one.
    Judge(2, NG);
    Judge(0, NG);
    EXPECT_THAT(TakeChanges(), IsEmpty());
    liveSession.SetResult(2, OK);
    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), ElementsAre("2 3.bmp OK"));

    m_viewModel.Select(0);
    m_viewModel.SetList(&m_list);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 1.bmp OK", "2 c.png NG"));
}

TEST_F(CSelectionViewModelTest, shouldTellThePositionOfTheSameImageInAnotherList)
{
    // The folder of a capture can be inspected as a dataset too.
    CInspectionListModel liveList;
    CInspectionSession liveSession{liveList};
    liveSession.Replace({MakeItem("1.bmp", std::nullopt, OK), MakeItem("2.bmp", std::nullopt, OK)});
    Replace({MakeItem("2.bmp", std::nullopt, OK)});
    TakeChanges();

    m_viewModel.SetList(&liveList);

    EXPECT_THAT(TakeChanges(), ElementsAre("1 2.bmp OK"));
}

TEST_F(CSelectionViewModelTest, shouldShowNoImageOfAListWithoutInspectedImages)
{
    CInspectionListModel liveList;

    m_viewModel.SetList(&liveList);
    m_viewModel.SetList(&m_list);
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Replace({MakeItem("a.png")});
    Judge(0, OK);
    m_viewModel.SetList(&liveList);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK", "-1  —"));
}

TEST_F(CSelectionViewModelTest, shouldKeepTheSelectionWhenItGetsTheSameList)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    Judge(0, OK);
    Judge(1, NG);
    m_viewModel.Select(0);
    TakeChanges();

    m_viewModel.SetList(&m_list);
    Judge(2, OK);

    EXPECT_THAT(TakeChanges(), IsEmpty());
    EXPECT_EQ(m_viewModel.GetIndex(), 0);
}

TEST_F(CSelectionViewModelTest, shouldRefuseToBeWithoutAList)
{
    Replace({MakeItem("a.png")});

    EXPECT_THROW(m_viewModel.SetList(nullptr), std::invalid_argument);

    Judge(0, OK);
    EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK"));
}

TEST_F(CSelectionViewModelTest, shouldSelectTheFirstImageThatCouldNotBeRead)
{
    Replace({MakeItem("a.png", std::nullopt, OK), MakeItem("b.png", std::nullopt, UNREADABLE), MakeItem("c.png", std::nullopt, UNREADABLE), MakeItem("d.png")});
    TakeChanges();

    m_viewModel.SelectFirstUnreadable();
    // It is a selection of the person, so the inspection does not move it.
    Judge(3, OK);

    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png 읽지 못함"));
}

TEST_F(CSelectionViewModelTest, shouldKeepFollowingWhenEveryImageCouldBeRead)
{
    m_viewModel.SelectFirstUnreadable();
    Replace({MakeItem("a.png", std::nullopt, OK), MakeItem("b.png")});
    TakeChanges();

    m_viewModel.SelectFirstUnreadable();
    EXPECT_THAT(TakeChanges(), IsEmpty());

    Judge(1, NG);
    EXPECT_THAT(TakeChanges(), ElementsAre("1 b.png NG"));
}

TEST_F(CSelectionViewModelTest, shouldChangeTheImageAtOnceWhileAnotherIsBeingInspected)
{
    Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    std::latch inspecting{1};
    std::latch selected{1};
    {
        const std::jthread worker{[this, &inspecting, &selected] {
            m_session.SetResult(0, OK);
            inspecting.count_down();
            selected.wait();
            m_session.SetResult(1, NG);
        }};
        inspecting.wait();
        QCoreApplication::processEvents();

        // The worker is still busy, and no event has to be processed.
        m_viewModel.Select(2);
        EXPECT_THAT(TakeChanges(), ElementsAre("0 a.png OK", "2 c.png —"));
        EXPECT_EQ(m_viewModel.GetSource(), MakeImageUrl("/images/c.png"));
        selected.count_down();
    }

    QCoreApplication::processEvents();
    EXPECT_THAT(TakeChanges(), IsEmpty());
}

/** @brief Pick a number below `count` at random. */
static size_t Pick(std::mt19937& random, size_t count)
{
    return std::uniform_int_distribution<size_t>{0, count - 1}(random);
}

/** @brief Add a line to a list or judge one, as picked at random. */
static void ChangeLineAtRandom(CInspectionSession& session, std::mt19937& random)
{
    const std::vector<CInspectionResult> results{OK, NG, SIZE_DIFFERS, UNREADABLE};
    const size_t action = Pick(random, 6);
    const std::string sName = std::format("{}.bmp", session.GetItems().size() + 1);
    if (action == 0)
    {
        session.Append(MakeItem(sName));
    }
    else if (action == 1)
    {
        session.Append(MakeItem(sName, std::nullopt, results[Pick(random, results.size())]));
    }
    else
    {
        session.SetResult(Pick(random, session.GetItems().size()), results[Pick(random, results.size())]);
    }
}

/** @brief Change a list at random, let the changes appear one by one or all at once, and write which image is shown in the end. */
static std::string ShowRandomChanges(unsigned int uSeed, bool bOneByOne)
{
    std::mt19937 random{uSeed};
    CInspectionListModel list;
    CInspectionSession session{list};
    session.Replace({MakeItem("a.png"), MakeItem("b.png", std::nullopt, OK), MakeItem("c.png"), MakeItem("d.png", std::nullopt, NG), MakeItem("e.png")});
    QCoreApplication::processEvents();
    CSelectionViewModel viewModel{list};
    if (Pick(random, 2) == 0)
    {
        viewModel.Select(static_cast<int>(Pick(random, 5)));
    }

    // The whole list changes only at the beginning, because nobody needs to see what happened before that.
    if (const size_t change = Pick(random, 3); change == 0)
    {
        session.Replace({MakeItem("a.png"), MakeItem("b.png"), MakeItem("c.png")});
    }
    else if (change == 1)
    {
        session.ReplaceResults({NG, OK}, {.pReference = nullptr, .sensitivity = CSensitivity{}});
    }
    for (size_t changeCount = Pick(random, 8); changeCount > 0; --changeCount)
    {
        if (bOneByOne)
        {
            QCoreApplication::processEvents();
        }
        ChangeLineAtRandom(session, random);
    }
    QCoreApplication::processEvents();

    EXPECT_EQ(GetNames(list.GetItems()), GetNames(session.GetItems()));
    EXPECT_EQ(GetResults(list.GetItems()), GetResults(session.GetItems()));
    EXPECT_EQ(list.GetSummary().inspectedCount, session.GetSummary().inspectedCount);
    EXPECT_EQ(list.GetSummary().ngCount, session.GetSummary().ngCount);
    return GetShown(viewModel);
}

TEST(SelectionViewModelTest, shouldShowTheSameAfterManyChangesAtOnceAsAfterEachOne)
{
    for (unsigned int uSeed = 0; uSeed < 2000; ++uSeed)
    {
        ASSERT_EQ(ShowRandomChanges(uSeed, false), ShowRandomChanges(uSeed, true)) << "with the seed " << uSeed;
    }
}

/** @brief Show one image and let `getText` write what the view model has of it. */
template <typename Function>
static std::string ShowAs(const InspectionItem& item, Function getText)
{
    CInspectionListModel list;
    CInspectionSession session{list};
    session.Replace({item});
    QCoreApplication::processEvents();
    CSelectionViewModel viewModel{list};
    viewModel.Select(0);
    return getText(viewModel);
}

/** @brief Write the verdict that an image shows: kind, large letters and the line below. */
static std::string ShowVerdict(std::optional<CInspectionResult> result)
{
    return ShowAs(MakeItem("a.png", std::nullopt, std::move(result)), [](const CSelectionViewModel& viewModel) {
        return std::format("{} | {} | {}", viewModel.GetVerdictKind().toStdString(), viewModel.GetVerdictText().toStdString(), viewModel.GetDetailText().toStdString());
    });
}

/** @brief Write how an image compares its verdict with the truth: truth, comparison and its kind. */
static std::string ShowTruth(const std::string& sName, std::optional<Truth> truth, std::optional<CInspectionResult> result)
{
    return ShowAs(MakeItem(sName, truth, std::move(result)), [](const CSelectionViewModel& viewModel) {
        return std::format("{} | {} | {}", viewModel.GetTruthText().toStdString(), viewModel.GetMatchText().toStdString(), viewModel.GetMatchKind().toStdString());
    });
}

/** @brief Write the defect regions that are listed next to an image, and how many are not. */
static std::string ShowRegionList(const CInspectionResult& result)
{
    return ShowAs(MakeItem("a.png", std::nullopt, result), [](const CSelectionViewModel& viewModel) {
        std::string sLines;
        for (const QVariantList listed = viewModel.GetListedRegions(); const QVariant& region : listed)
        {
            const QVariantMap line = region.toMap();
            sLines += std::format("{} {}, ", line["number"].toInt(), line["areaText"].toString().toStdString());
        }

        return sLines + viewModel.GetMoreRegionsText().toStdString();
    });
}

/** @brief Tell whether an image says that there was no reference. */
static bool ShowsNoReference(std::optional<CInspectionResult> result)
{
    return ShowAs(MakeItem("a.png", std::nullopt, std::move(result)), [](const CSelectionViewModel& viewModel) { return viewModel.HasNoReference() ? "yes" : "no"; }) == "yes";
}

TEST(SelectionViewModelTest, shouldBeginWithTheLastInspectedImageOfItsList)
{
    CInspectionListModel list;
    CInspectionSession session{list};
    session.Replace({MakeItem("a.png", std::nullopt, OK), MakeItem("b.png", std::nullopt, NG), MakeItem("c.png")});
    QCoreApplication::processEvents();

    const CSelectionViewModel viewModel{list};

    EXPECT_EQ(GetShown(viewModel), "1 b.png NG");
}

TEST(SelectionViewModelTest, shouldShowTheNameTheAddressAndTheSizeOfTheImage)
{
    const auto getImage = [](const CSelectionViewModel& viewModel) {
        EXPECT_EQ(viewModel.GetSource(), MakeImageUrl("/images/긁힘/너트 1.png"));
        return std::format("{} | {}×{}", viewModel.GetCaption().toStdString(), viewModel.GetImageWidth(), viewModel.GetImageHeight());
    };

    EXPECT_EQ(ShowAs(MakeItem("긁힘/너트 1.png", std::nullopt, OK), getImage), "긁힘/너트 1.png | 4096×3000");
    EXPECT_EQ(ShowAs(MakeItem("긁힘/너트 1.png", std::nullopt, SIZE_DIFFERS), getImage), "긁힘/너트 1.png | 4096×3000");
    // The size comes with the result, and a file that could not be read has none.
    EXPECT_EQ(ShowAs(MakeItem("긁힘/너트 1.png"), getImage), "긁힘/너트 1.png | 0×0");
    EXPECT_EQ(ShowAs(MakeItem("긁힘/너트 1.png", std::nullopt, UNREADABLE), getImage), "긁힘/너트 1.png | 0×0");
}

TEST(SelectionViewModelTest, shouldWriteEveryVerdictLikeTheMockup)
{
    EXPECT_EQ(ShowVerdict(std::nullopt), " | — | 아직 검사하지 않았습니다");
    EXPECT_EQ(ShowVerdict(OK), "ok | OK | 불량 없음");
    EXPECT_EQ(ShowVerdict(MakeNg({12})), "ng | NG | 불량 1곳");
    EXPECT_EQ(ShowVerdict(MakeNg({12, 12, 12, 12, 12, 12, 12})), "ng | NG | 불량 7곳");
    EXPECT_EQ(ShowVerdict(NO_REFERENCE), "none | 판정 안 함 | 검사 기준 없음");
    EXPECT_EQ(ShowVerdict(SIZE_DIFFERS), "none | 판정 안 함 | 크기가 다름");
    EXPECT_EQ(ShowVerdict(PART_NOT_FOUND), "none | 판정 안 함 | 부품을 찾지 못함");
    EXPECT_EQ(ShowVerdict(UNREADABLE), "unreadable | 읽지 못함 | 파일을 읽지 못해 검사하지 않았습니다");
}

TEST(SelectionViewModelTest, shouldSayThatThereIsNoReferenceOnlyThen)
{
    EXPECT_TRUE(ShowsNoReference(NO_REFERENCE));

    EXPECT_FALSE(ShowsNoReference(SIZE_DIFFERS));
    EXPECT_FALSE(ShowsNoReference(PART_NOT_FOUND));
    EXPECT_FALSE(ShowsNoReference(OK));
    EXPECT_FALSE(ShowsNoReference(UNREADABLE));
    EXPECT_FALSE(ShowsNoReference(std::nullopt));
}

TEST(SelectionViewModelTest, shouldCompareTheVerdictWithTheTruthLikeTheMockup)
{
    EXPECT_EQ(ShowTruth("good/000.png", Truth::Good, OK), "정답: 정상 (good 폴더) | 판정이 정답과 같습니다 | match");
    EXPECT_EQ(ShowTruth("good/000.png", Truth::Good, NG), "정답: 정상 (good 폴더) | 정상을 불량으로 잘못 봤습니다 | miss");
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, NG), "정답: 불량 (bent 폴더) | 판정이 정답과 같습니다 | match");
    // The folder right below the selected one tells the truth, not the last one.
    EXPECT_EQ(ShowTruth("scratch/deep/000.png", Truth::Defect, OK), "정답: 불량 (scratch 폴더) | 불량을 놓쳤습니다 | miss");
}

TEST(SelectionViewModelTest, shouldSayThatADefectWasMissedWhenItCouldNotBeJudged)
{
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, SIZE_DIFFERS), "정답: 불량 (bent 폴더) | 불량을 놓쳤습니다 | miss");
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, PART_NOT_FOUND), "정답: 불량 (bent 폴더) | 불량을 놓쳤습니다 | miss");
}

TEST(SelectionViewModelTest, shouldCompareNothingWithoutATruthOrAVerdict)
{
    EXPECT_EQ(ShowTruth("bent/000.png", std::nullopt, OK), " |  | ");
    EXPECT_EQ(ShowTruth("bent/000.png", std::nullopt, NG), " |  | ");
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, std::nullopt), " |  | ");
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, NO_REFERENCE), " |  | ");
    EXPECT_EQ(ShowTruth("good/000.png", Truth::Good, NO_REFERENCE), " |  | ");
    EXPECT_EQ(ShowTruth("bent/000.png", Truth::Defect, UNREADABLE), " |  | ");
    EXPECT_EQ(ShowTruth("good/000.png", Truth::Good, UNREADABLE), " |  | ");
    EXPECT_EQ(ShowTruth("good/000.png", Truth::Good, PART_NOT_FOUND), " |  | ");
}

TEST(SelectionViewModelTest, shouldListUpToFiveDefectRegions)
{
    EXPECT_EQ(ShowRegionList(OK), "");
    EXPECT_EQ(ShowRegionList(MakeNg({999})), "1 999픽셀, ");
    EXPECT_EQ(ShowRegionList(MakeNg({5, 4, 3, 2, 1})), "1 5픽셀, 2 4픽셀, 3 3픽셀, 4 2픽셀, 5 1픽셀, ");
    EXPECT_EQ(ShowRegionList(MakeNg({5, 4, 3, 2, 1, 6})), "1 6픽셀, 2 5픽셀, 3 4픽셀, 4 3픽셀, 5 2픽셀, 외 1곳");
    EXPECT_EQ(ShowRegionList(MakeNg({7900, 1, 1, 1, 1, 1, 1234567})), "1 1,234,567픽셀, 2 7,900픽셀, 3 1픽셀, 4 1픽셀, 5 1픽셀, 외 2곳");
}

TEST(SelectionViewModelTest, shouldGiveEveryDefectRegionToDraw)
{
    const std::string sNumbers = ShowAs(MakeItem("a.png", std::nullopt, MakeNg({7, 6, 5, 4, 3, 2, 1})), [](const CSelectionViewModel& viewModel) {
        std::string sText;
        for (const QVariantList regions = viewModel.GetRegions(); const QVariant& region : regions)
        {
            sText += region.toMap()["number"].toString().toStdString() + " ";
        }

        return sText;
    });

    EXPECT_EQ(sNumbers, "1 2 3 4 5 6 7 ");
}

TEST(SelectionViewModelTest, shouldHaveThePropertiesOfTheDesign)
{
    const QMetaObject& type = CSelectionViewModel::staticMetaObject;
    std::vector<std::string> properties;
    for (int iProperty = type.propertyOffset(); iProperty < type.propertyCount(); ++iProperty)
    {
        const QMetaProperty property = type.property(iProperty);
        EXPECT_FALSE(property.isWritable()) << property.name();
        EXPECT_EQ(property.notifySignal().name(), "Changed") << property.name();
        properties.push_back(std::format("{}: {}", property.name(), property.typeName()));
    }

    EXPECT_THAT(properties, ElementsAre("index: int", "source: QUrl", "caption: QString", "imageWidth: int", "imageHeight: int",
                                        "verdictKind: QString", "verdictText: QString", "detailText: QString", "noReference: bool",
                                        "regions: QVariantList", "listedRegions: QVariantList", "moreRegionsText: QString",
                                        "truthText: QString", "matchText: QString", "matchKind: QString"));
}

TEST(SelectionViewModelTest, shouldBeATypeThatQmlReceivesAndFollows)
{
    CInspectionListModel list;
    CInspectionSession session{list};
    session.Replace({MakeItem("bent/a.png", Truth::Defect), MakeItem("bent/b.png", Truth::Defect)});
    QCoreApplication::processEvents();
    CSelectionViewModel viewModel{list};
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, R"(QtObject {
        required property SelectionViewModel selection
        readonly property list<string> shown: [
            selection.index, selection.source, selection.caption, selection.imageWidth, selection.imageHeight,
            selection.verdictKind, selection.verdictText, selection.detailText, selection.noReference
        ]
        readonly property string regions: selection.regions.map(region => region.number + ": " + region.points.map(point => point.x + "," + point.y).join(" ")).join(" / ")
        readonly property string listedRegions: selection.listedRegions.map(region => region.number + ": " + region.areaText).join(" / ") + selection.moreRegionsText
        readonly property string truth: [selection.truthText, selection.matchText, selection.matchKind].join(" / ")
        function show(): string { return [...shown, regions, listedRegions, truth].join("\n") }
        function press(index: int) { selection.Select(index) }
    })");

    const std::unique_ptr<QObject> pObject{pComponent->createWithInitialProperties({{"selection", QVariant::fromValue(&viewModel)}})};
    ASSERT_NE(pObject, nullptr) << pComponent->errorString().toStdString();
    const auto show = [&pObject] {
        QString shown;
        EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "show", qReturnArg(shown)));
        return shown.toStdString();
    };
    EXPECT_EQ(show(), "-1\n\n\n0\n0\n\n—\n아직 검사하지 않았습니다\nfalse\n\n\n /  / ");

    const DefectRegion small{.outline = {{0.5F, 1.25F}, {5.0F, 1.0F}, {0.0F, 5.0F}}, .iArea = 12};
    const DefectRegion large{.outline = {{4095.5F, 2999.5F}, {4000.0F, 2999.5F}, {4095.5F, 2900.0F}}, .iArea = 4750};
    session.SetResult(0, CInspectionResult::Ng(IMAGE_SIZE, {small, large}));
    QCoreApplication::processEvents();
    EXPECT_EQ(show(), "0\n" + viewModel.GetSource().toString().toStdString() +
                          "\nbent/a.png\n4096\n3000\nng\nNG\n불량 2곳\nfalse\n"
                          "1: 4095.5,2999.5 4000,2999.5 4095.5,2900 / 2: 0.5,1.25 5,1 0,5\n"
                          "1: 4,750픽셀 / 2: 12픽셀\n"
                          "정답: 불량 (bent 폴더) / 판정이 정답과 같습니다 / match");

    EXPECT_TRUE(QMetaObject::invokeMethod(pObject.get(), "press", 1));
    EXPECT_EQ(viewModel.GetIndex(), 1);
    session.SetResult(1, NO_REFERENCE);
    QCoreApplication::processEvents();
    EXPECT_THAT(show(), HasSubstr("none\n판정 안 함\n검사 기준 없음\ntrue\n\n\n /  / "));
}

TEST(SelectionViewModelTest, shouldNotBeMadeInQml)
{
    QQmlEngine engine;
    const std::unique_ptr<QQmlComponent> pComponent = MakeComponent(engine, "SelectionViewModel {}");

    const std::unique_ptr<QObject> pObject{pComponent->create()};

    EXPECT_EQ(pObject, nullptr);
    // QML knows the type, so the reason is not an unknown name.
    EXPECT_THAT(pComponent->errorString().toStdString(), HasSubstr("made in C++"));
}
