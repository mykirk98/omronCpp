#include "FolderSelection.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core/types.hpp>

#include "FakeImageFolder.h"
#include "FakeLogger.h"
#include "FakeSessionObserver.h"
#include "FakeSettingsRepository.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "Notice.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "VerdictBasis.h"

using testing::ElementsAre;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::Optional;
using testing::VariantWith;

static const std::filesystem::path OLD_FOLDER = "/images/old";
static const std::filesystem::path NEW_FOLDER = "/images/new";
static const CInspectionResult OLD_RESULT = CInspectionResult::Ok(cv::Size{700, 700});

/** @brief A program in which a person selected the old folder and inspected the first of its two images. */
class CFolderSelectionTest : public testing::Test
{
protected:
    CFolderSelectionTest()
    {
        m_settings.SetDatasetFolder(OLD_FOLDER);
        m_session.Replace({InspectionItem{.file = OLD_FOLDER / "1.png", .sName = "1.png", .truth = std::nullopt, .capturedAt = std::nullopt, .result = std::nullopt},
                           InspectionItem{.file = OLD_FOLDER / "2.png", .sName = "2.png", .truth = std::nullopt, .capturedAt = std::nullopt, .result = std::nullopt}});
        m_session.SetResult(m_session.BeginRun(VerdictBasis{}), OLD_RESULT);
        m_oldCallCount = m_observer.GetCalls().size();
        m_oldSaveCount = m_repository.GetSaves().size();
    }

    /** @brief Check that the folder, the list with its verdicts and the settings are the old ones, and that nobody was told of a change. */
    void ExpectNothingChanged() const
    {
        EXPECT_THAT(m_session.GetItems(), ElementsAre(FieldsAre(OLD_FOLDER / "1.png", "1.png", std::nullopt, std::nullopt, Optional(OLD_RESULT)),
                                                      FieldsAre(OLD_FOLDER / "2.png", "2.png", std::nullopt, std::nullopt, std::nullopt)));
        EXPECT_EQ(m_session.GetBasis(), VerdictBasis{});
        EXPECT_EQ(m_observer.GetCalls().size(), m_oldCallCount);
        EXPECT_EQ(m_settings.Get().datasetFolder, OLD_FOLDER);
        EXPECT_EQ(m_repository.GetSaves().size(), m_oldSaveCount);
    }

    /** @brief Check that a stop left no trace: no count, no notice, no line in the log and no change. */
    void ExpectStopped(const FolderSelectionOutcome& outcome) const
    {
        EXPECT_FALSE(outcome.imageCount.has_value());
        EXPECT_FALSE(outcome.notice.has_value());
        EXPECT_THAT(m_logger.GetLines(), IsEmpty());
        ExpectNothingChanged();
    }

    CFakeImageFolder m_lister;
    CFakeSessionObserver m_observer;
    CInspectionSession m_session{m_observer};
    CFakeSettingsRepository m_repository;
    CFakeLogger m_logger;
    CSettingsKeeper m_settings{m_repository, m_logger};
    CFolderSelection m_selection{m_lister, m_session, m_settings, m_logger};
    size_t m_oldCallCount = 0;
    size_t m_oldSaveCount = 0;
};

TEST_F(CFolderSelectionTest, shouldReplaceTheListAndItsVerdictsWithTheImagesOfTheNewFolder)
{
    m_lister.SetFiles(NEW_FOLDER, {"good/10.png", "notes.txt", "good/2.png", "bent/1.png"});

    const FolderSelectionOutcome outcome = m_selection.Run(NEW_FOLDER, {});

    EXPECT_EQ(outcome.imageCount, 3U);
    EXPECT_FALSE(outcome.notice.has_value());
    const auto isNewList = ElementsAre(FieldsAre(NEW_FOLDER / "bent/1.png", "bent/1.png", Optional(Truth::Defect), std::nullopt, std::nullopt),
                                       FieldsAre(NEW_FOLDER / "good/2.png", "good/2.png", Optional(Truth::Good), std::nullopt, std::nullopt),
                                       FieldsAre(NEW_FOLDER / "good/10.png", "good/10.png", Optional(Truth::Good), std::nullopt, std::nullopt));
    EXPECT_THAT(m_session.GetItems(), isNewList);
    EXPECT_FALSE(m_session.GetBasis().has_value());
    const std::vector<SessionCall> calls = m_observer.GetCalls();
    ASSERT_EQ(calls.size(), m_oldCallCount + 1);
    EXPECT_THAT(calls.back(), VariantWith<ListReplacedCall>(testing::Field(&ListReplacedCall::items, isNewList)));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CFolderSelectionTest, shouldSaveTheFolderEvenWithASingleImage)
{
    m_lister.SetFiles(NEW_FOLDER, {"1.png"});

    EXPECT_EQ(m_selection.Run(NEW_FOLDER, {}).imageCount, 1U);

    EXPECT_EQ(m_settings.Get().datasetFolder, NEW_FOLDER);
    const std::vector<Settings> saves = m_repository.GetSaves();
    ASSERT_EQ(saves.size(), m_oldSaveCount + 1);
    EXPECT_EQ(saves.back().datasetFolder, NEW_FOLDER);
}

TEST_F(CFolderSelectionTest, shouldKeepEverythingWhenTheFolderHasNoImages)
{
    m_lister.SetFiles(NEW_FOLDER, {"notes.txt"});

    const FolderSelectionOutcome outcome = m_selection.Run(NEW_FOLDER, {});

    EXPECT_FALSE(outcome.imageCount.has_value());
    EXPECT_THAT(outcome.notice, Optional(VariantWith<FolderHasNoImages>(testing::_)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folder_has_no_images cause="no image files in /images/new")"));
    ExpectNothingChanged();
}

TEST_F(CFolderSelectionTest, shouldKeepEverythingWhenTheFolderCannotBeRead)
{
    const FolderSelectionOutcome outcome = m_selection.Run(NEW_FOLDER, {});

    EXPECT_FALSE(outcome.imageCount.has_value());
    EXPECT_THAT(outcome.notice, Optional(VariantWith<FolderHasNoImages>(testing::_)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folder_has_no_images cause="cannot read /images/new: No such file or directory")"));
    ExpectNothingChanged();
}

TEST_F(CFolderSelectionTest, shouldLogWhenAFolderMayNotBeRead)
{
    m_lister.SetUnreadable(NEW_FOLDER, "Operation not permitted");

    EXPECT_THAT(m_selection.Run(NEW_FOLDER, {}).notice, Optional(VariantWith<FolderHasNoImages>(testing::_)));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folder_has_no_images cause="cannot read /images/new: Operation not permitted")"));
}

TEST_F(CFolderSelectionTest, shouldLogTheFoldersBelowThatCannotBeRead)
{
    m_lister.SetFiles(NEW_FOLDER, {"good/1.png"}, {{.folder = NEW_FOLDER / "bent", .sCause = "Permission denied"}, {.folder = NEW_FOLDER / "scratch", .sCause = "Permission denied"}});

    const FolderSelectionOutcome outcome = m_selection.Run(NEW_FOLDER, {});

    EXPECT_EQ(outcome.imageCount, 1U);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_EQ(m_settings.Get().datasetFolder, NEW_FOLDER);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folders_skipped skipped_count=2 folder=/images/new/bent cause="Permission denied")"));
}

TEST_F(CFolderSelectionTest, shouldLogTheFoldersBelowEvenWhenTheRestHasNoImages)
{
    m_lister.SetFiles(NEW_FOLDER, {"notes.txt"}, {{.folder = NEW_FOLDER / "bent", .sCause = "Permission denied"}});

    EXPECT_THAT(m_selection.Run(NEW_FOLDER, {}).notice, Optional(VariantWith<FolderHasNoImages>(testing::_)));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folders_skipped skipped_count=1 folder=/images/new/bent cause="Permission denied")",
                                                 R"([warning] folder_has_no_images cause="no image files in /images/new")"));
    ExpectNothingChanged();
}

TEST_F(CFolderSelectionTest, shouldNotEvenLookAtTheFolderWhenStoppedBefore)
{
    m_lister.SetFiles(NEW_FOLDER, {"1.png"});
    std::stop_source stopSource;
    stopSource.request_stop();

    ExpectStopped(m_selection.Run(NEW_FOLDER, stopSource.get_token()));

    EXPECT_THAT(m_lister.GetListedFolders(), IsEmpty());
}

TEST_F(CFolderSelectionTest, shouldChangeNothingWhenStoppedWhileTheFolderIsListed)
{
    m_lister.SetFiles(NEW_FOLDER, {"1.png"});
    std::stop_source stopSource;
    m_lister.SetOnList([&stopSource] { stopSource.request_stop(); });

    ExpectStopped(m_selection.Run(NEW_FOLDER, stopSource.get_token()));

    EXPECT_THAT(m_lister.GetListedFolders(), ElementsAre(NEW_FOLDER));
}

TEST_F(CFolderSelectionTest, shouldGiveNoNoticeWhenStoppedAfterTheFolderCouldNotBeRead)
{
    std::stop_source stopSource;
    m_lister.SetOnListed([&stopSource] { stopSource.request_stop(); });

    ExpectStopped(m_selection.Run(NEW_FOLDER, stopSource.get_token()));
}
