#include "Startup.h"

#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeImageFolder.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "FakeSessionObserver.h"
#include "FakeSettingsRepository.h"
#include "ISettingsRepository.h"
#include "InspectionItem.h"
#include "InspectionSession.h"
#include "Mode.h"
#include "Notice.h"
#include "ReferenceInfo.h"
#include "ReferenceShelf.h"
#include "SampleReference.h"
#include "SampleSettings.h"
#include "Settings.h"
#include "SettingsKeeper.h"
#include "Workspace.h"

using testing::ElementsAre;
using testing::Field;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::SizeIs;
using testing::VariantWith;

static const std::filesystem::path FOLDER = "/datasets/metal_nut";

/** @brief Make settings of which every value differs from the initial one, except the mode. */
static Settings MakeUsedSettings(Mode mode)
{
    return Settings{.mode = mode, .datasetFolder = FOLDER, .cameraSerial = "SERIAL_A", .sensitivity = MakeSensitivity(8), .workspace = Workspace::Camera};
}

static testing::Matcher<const Notice&> IsLastFolderMissing()
{
    return VariantWith<LastFolderMissing>(Field(&LastFolderMissing::folder, FOLDER));
}

static testing::Matcher<const Notice&> IsReferenceUnreadable(Mode mode)
{
    return VariantWith<ReferenceUnreadable>(Field(&ReferenceUnreadable::mode, mode));
}

/** @brief Name a reference, so that a failed test shows which one it is. */
static std::string GetName(const std::optional<ReferenceInfo>& reference)
{
    return reference ? reference->sName : "(none)";
}

/**
 * @brief When `CStoppingSettingsRepository` requests the stop.
 */
enum class StopTime
{
    Load, ///< While the settings are read
    Save  ///< While the settings are written, at the first time and at every later one
};

/**
 * @brief Settings that are read or written just when a stop is requested.
 */
class CStoppingSettingsRepository final : public ISettingsRepository
{
public:
    /**
     * @param repository Holds the settings; must outlive this object.
     * @param stopSource Gets the request; must outlive this object.
     * @param stopTime When the request comes.
     */
    CStoppingSettingsRepository(ISettingsRepository& repository, std::stop_source& stopSource, StopTime stopTime)
        : m_repository{repository},
          m_stopSource{stopSource},
          m_stopTime{stopTime}
    {
    }

    [[nodiscard]] std::expected<std::optional<Settings>, std::string> Load() const override
    {
        StopAt(StopTime::Load);
        return m_repository.Load();
    }

    [[nodiscard]] std::expected<void, std::string> Save(const Settings& settings) override
    {
        StopAt(StopTime::Save);
        return m_repository.Save(settings);
    }

private:
    void StopAt(StopTime time) const
    {
        if (time == m_stopTime)
        {
            m_stopSource.request_stop();
        }
    }

    ISettingsRepository& m_repository;
    std::stop_source& m_stopSource;
    const StopTime m_stopTime;
};

class CStartupTest : public testing::Test
{
protected:
    [[nodiscard]] std::optional<StartupOutcome> Run(bool bCameraSdk, std::stop_token stopToken = {})
    {
        return CStartup{m_settings, m_references, m_session, {.lister = m_lister, .logger = m_logger}, bCameraSdk}.Run(std::move(stopToken));
    }

    /** @brief Save a reference for each mode, named after the mode. */
    void SaveReferences()
    {
        m_referenceRepository.SetLoadResult(Mode::Dataset, MakeSampleReference("files"));
        m_referenceRepository.SetLoadResult(Mode::Live, MakeSampleReference("camera"));
    }

    /** @brief Expect that the start left the saved settings, the list and the log alone, and loaded no reference. */
    void ExpectNothingChanged() const
    {
        EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
        EXPECT_THAT(m_observer.GetCalls(), IsEmpty());
        EXPECT_THAT(m_logger.GetLines(), IsEmpty());
        EXPECT_THAT(m_referenceRepository.GetLoadedModes(), IsEmpty());
    }

    CFakeSettingsRepository m_settingsRepository;
    CFakeReferenceRepository m_referenceRepository;
    CFakeImageFolder m_lister;
    CFakeLogger m_logger;
    CFakeSessionObserver m_observer;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    CReferenceShelf m_references{m_referenceRepository, m_logger};
    CInspectionSession m_session{m_observer};
};

TEST_F(CStartupTest, shouldStartWithTheInitialStateWhenNothingWasSaved)
{
    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    const Settings initial{.mode = Mode::Dataset, .datasetFolder = std::nullopt, .cameraSerial = std::nullopt, .sensitivity = MakeSensitivity(5), .workspace = Workspace::Inspect};
    EXPECT_THAT(outcome->settings, Equals(initial));
    EXPECT_EQ(outcome->workspace, Workspace::Inspect);
    EXPECT_FALSE(outcome->datasetReference);
    EXPECT_FALSE(outcome->liveReference);
    EXPECT_THAT(outcome->notices, IsEmpty());
    EXPECT_THAT(m_session.GetItems(), IsEmpty());
    EXPECT_THAT(m_lister.GetListedFolders(), IsEmpty());
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CStartupTest, shouldTakeOverWhatWasSavedInEitherMode)
{
    SaveReferences();
    m_lister.SetFiles(FOLDER, {"good/001.png"});

    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        m_settingsRepository.SetLoadResult(MakeUsedSettings(mode));

        const std::optional<StartupOutcome> outcome = Run(true);

        ASSERT_TRUE(outcome);
        EXPECT_THAT(outcome->settings, Equals(MakeUsedSettings(mode)));
        EXPECT_THAT(m_settings.Get(), Equals(MakeUsedSettings(mode)));
        EXPECT_EQ(GetName(outcome->datasetReference), "files");
        EXPECT_EQ(GetName(outcome->liveReference), "camera");
        EXPECT_THAT(outcome->notices, IsEmpty());
        EXPECT_FALSE(outcome->bOtherReferenceUnreadable);
        EXPECT_THAT(m_session.GetItems(), SizeIs(1));
    }

    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CStartupTest, shouldStartInTheWorkspaceThatWasUsedLast)
{
    m_lister.SetFiles(FOLDER, {"001.png"});

    for (const Workspace workspace : {Workspace::Inspect, Workspace::Camera})
    {
        Settings settings = MakeUsedSettings(Mode::Dataset);
        settings.workspace = workspace;
        m_settingsRepository.SetLoadResult(settings);

        const std::optional<StartupOutcome> outcome = Run(true);

        ASSERT_TRUE(outcome);
        EXPECT_EQ(outcome->workspace, workspace);
        EXPECT_THAT(outcome->settings, Equals(settings));
    }

    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
}

TEST_F(CStartupTest, shouldListTheImagesOfTheFolderWithoutInspectingThem)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));
    SaveReferences();
    m_lister.SetFiles(FOLDER, {"scratch/10.png", "scratch/2.png", "readme.txt", "good/001.png"});

    ASSERT_TRUE(Run(true));

    EXPECT_THAT(m_session.GetItems(), ElementsAre(FieldsAre(FOLDER / "good/001.png", "good/001.png", Truth::Good, std::nullopt, std::nullopt),
                                                  FieldsAre(FOLDER / "scratch/2.png", "scratch/2.png", Truth::Defect, std::nullopt, std::nullopt),
                                                  FieldsAre(FOLDER / "scratch/10.png", "scratch/10.png", Truth::Defect, std::nullopt, std::nullopt)));
    EXPECT_FALSE(m_session.GetBasis());
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre(VariantWith<ListReplacedCall>(Field(&ListReplacedCall::items, SizeIs(3)))));
}

TEST_F(CStartupTest, shouldKeepAFolderWithoutImages)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));
    m_lister.SetFiles(FOLDER, {"readme.txt"});

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(MakeUsedSettings(Mode::Dataset)));
    EXPECT_THAT(outcome->notices, IsEmpty());
    EXPECT_THAT(m_session.GetItems(), IsEmpty());
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CStartupTest, shouldSelectNoFolderAndTellWhenTheLastOneIsMissing)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    Settings withoutFolder = MakeUsedSettings(Mode::Live);
    withoutFolder.datasetFolder.reset();

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(withoutFolder));
    EXPECT_THAT(outcome->notices, ElementsAre(IsLastFolderMissing()));
    EXPECT_THAT(m_session.GetItems(), IsEmpty());
    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Equals(withoutFolder)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] last_folder_missing folder=/datasets/metal_nut cause="the folder does not exist or cannot be read: No such file or directory")"));
}

TEST_F(CStartupTest, shouldLogWhenTheLastFolderMayNotBeRead)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));
    m_lister.SetUnreadable(FOLDER, "Operation not permitted");

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->notices, ElementsAre(IsLastFolderMissing()));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] last_folder_missing folder=/datasets/metal_nut cause="the folder does not exist or cannot be read: Operation not permitted")"));
}

TEST_F(CStartupTest, shouldLogTheFoldersBelowThatCannotBeReadAndGoOnWithTheRest)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));
    m_lister.SetFiles(FOLDER, {"good/001.png"}, {{.folder = FOLDER / "bent", .sCause = "Permission denied"}, {.folder = FOLDER / "scratch", .sCause = "Permission denied"}});

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(MakeUsedSettings(Mode::Dataset)));
    EXPECT_THAT(outcome->notices, IsEmpty());
    EXPECT_THAT(m_session.GetItems(), SizeIs(1));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] folders_skipped skipped_count=2 folder=/datasets/metal_nut/bent cause="Permission denied")"));
}

TEST_F(CStartupTest, shouldUseTheReferencesWhenTheSettingsCannotBeRead)
{
    m_settingsRepository.SetLoadResult(std::unexpected{"not json"});
    SaveReferences();

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(Settings{}));
    EXPECT_EQ(outcome->workspace, Workspace::Inspect);
    EXPECT_EQ(GetName(outcome->datasetReference), "files");
    EXPECT_EQ(GetName(outcome->liveReference), "camera");
    EXPECT_THAT(outcome->notices, ElementsAre(VariantWith<SettingsUnreadable>(testing::_)));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] settings_unreadable cause="not json")"));
    // The unreadable file stays as it is until a person changes something.
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());
}

TEST_F(CStartupTest, shouldTellAboutTheReferenceOfTheModeInUse)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        const Mode otherMode = mode == Mode::Dataset ? Mode::Live : Mode::Dataset;
        Settings settings = MakeUsedSettings(mode);
        settings.datasetFolder.reset();
        m_settingsRepository.SetLoadResult(settings);
        m_referenceRepository.SetLoadResult(mode, std::unexpected{"not_gzip"});
        m_referenceRepository.SetLoadResult(otherMode, MakeSampleReference("other"));

        const std::optional<StartupOutcome> outcome = Run(true);

        ASSERT_TRUE(outcome);
        EXPECT_THAT(outcome->notices, ElementsAre(IsReferenceUnreadable(mode)));
        EXPECT_FALSE(outcome->bOtherReferenceUnreadable);
        EXPECT_EQ(GetName(mode == Mode::Dataset ? outcome->datasetReference : outcome->liveReference), "(none)");
        EXPECT_EQ(GetName(mode == Mode::Dataset ? outcome->liveReference : outcome->datasetReference), "other");
    }

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] reference_unreadable mode=dataset cause=not_gzip", "[warning] reference_unreadable mode=live cause=not_gzip"));
}

TEST_F(CStartupTest, shouldLeaveTheReferenceOfTheOtherModeForLater)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        const Mode otherMode = mode == Mode::Dataset ? Mode::Live : Mode::Dataset;
        Settings settings = MakeUsedSettings(mode);
        settings.datasetFolder.reset();
        m_settingsRepository.SetLoadResult(settings);
        m_referenceRepository.SetLoadResult(mode, MakeSampleReference("current"));
        m_referenceRepository.SetLoadResult(otherMode, std::unexpected{"not_gzip"});

        const std::optional<StartupOutcome> outcome = Run(true);

        ASSERT_TRUE(outcome);
        EXPECT_THAT(outcome->notices, IsEmpty());
        EXPECT_TRUE(outcome->bOtherReferenceUnreadable);
        EXPECT_EQ(GetName(mode == Mode::Dataset ? outcome->datasetReference : outcome->liveReference), "current");
        EXPECT_EQ(GetName(mode == Mode::Dataset ? outcome->liveReference : outcome->datasetReference), "(none)");
    }

    // The log does not wait.
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] reference_unreadable mode=live cause=not_gzip", "[warning] reference_unreadable mode=dataset cause=not_gzip"));
}

TEST_F(CStartupTest, shouldStartInTheDatasetModeWithoutTheCameraSdk)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    SaveReferences();
    m_lister.SetFiles(FOLDER, {"001.png"});

    const std::optional<StartupOutcome> outcome = Run(false);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(MakeUsedSettings(Mode::Dataset)));
    EXPECT_THAT(m_settings.Get(), Equals(MakeUsedSettings(Mode::Dataset)));
    EXPECT_EQ(GetName(outcome->liveReference), "camera");
    EXPECT_THAT(outcome->notices, IsEmpty());
    EXPECT_THAT(m_session.GetItems(), SizeIs(1));
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CStartupTest, shouldStartInTheInspectionWithoutTheCameraSdkAndKeepTheSavedWorkspace)
{
    m_lister.SetFiles(FOLDER, {"001.png"});
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));

    const std::optional<StartupOutcome> inDatasetMode = Run(false);

    ASSERT_TRUE(inDatasetMode);
    EXPECT_EQ(inDatasetMode->workspace, Workspace::Inspect);
    EXPECT_THAT(m_settings.Get(), Equals(MakeUsedSettings(Mode::Dataset)));
    EXPECT_THAT(m_settingsRepository.GetSaves(), IsEmpty());

    // The live mode needs the camera SDK too, but it is replaced in the file.
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));

    const std::optional<StartupOutcome> inLiveMode = Run(false);

    ASSERT_TRUE(inLiveMode);
    EXPECT_EQ(inLiveMode->workspace, Workspace::Inspect);
    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Equals(MakeUsedSettings(Mode::Dataset))));
}

TEST_F(CStartupTest, shouldTellAboutTheSettingsBeforeTheReference)
{
    m_settingsRepository.SetLoadResult(std::unexpected{"not json"});
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"not_gzip"});
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"no_format"});

    const std::optional<StartupOutcome> outcome = Run(true);

    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->notices, ElementsAre(VariantWith<SettingsUnreadable>(testing::_), IsReferenceUnreadable(Mode::Dataset)));
    EXPECT_TRUE(outcome->bOtherReferenceUnreadable);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] settings_unreadable cause="not json")",
                                                 "[warning] reference_unreadable mode=dataset cause=not_gzip",
                                                 "[warning] reference_unreadable mode=live cause=no_format"));
}

TEST_F(CStartupTest, shouldTellAboutTheFolderBeforeTheReference)
{
    m_referenceRepository.SetLoadResult(Mode::Dataset, std::unexpected{"not_gzip"});
    m_referenceRepository.SetLoadResult(Mode::Live, std::unexpected{"no_format"});

    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Dataset));
    const std::optional<StartupOutcome> inDatasetMode = Run(true);
    ASSERT_TRUE(inDatasetMode);
    EXPECT_THAT(inDatasetMode->notices, ElementsAre(IsLastFolderMissing(), IsReferenceUnreadable(Mode::Dataset)));
    EXPECT_TRUE(inDatasetMode->bOtherReferenceUnreadable);

    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    const std::optional<StartupOutcome> inLiveMode = Run(true);
    ASSERT_TRUE(inLiveMode);
    EXPECT_THAT(inLiveMode->notices, ElementsAre(IsLastFolderMissing(), IsReferenceUnreadable(Mode::Live)));
    EXPECT_TRUE(inLiveMode->bOtherReferenceUnreadable);

    // Without the camera SDK the dataset mode is the one in use, whatever was saved.
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    const std::optional<StartupOutcome> withoutSdk = Run(false);
    ASSERT_TRUE(withoutSdk);
    EXPECT_THAT(withoutSdk->notices, ElementsAre(IsLastFolderMissing(), IsReferenceUnreadable(Mode::Dataset)));
    EXPECT_TRUE(withoutSdk->bOtherReferenceUnreadable);
}

TEST_F(CStartupTest, shouldLoadNothingWhenTheStopComesFirst)
{
    // Loading these would leave a line in the log.
    m_settingsRepository.SetLoadResult(std::unexpected{"not json"});
    std::stop_source stopSource;
    stopSource.request_stop();

    EXPECT_FALSE(Run(true, stopSource.get_token()));

    ExpectNothingChanged();
}

// In the tests below, a start that goes on would save another mode and no folder.

TEST_F(CStartupTest, shouldChangeNothingWhenStoppedWhileListingTheFolder)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    std::stop_source stopSource;
    m_lister.SetOnList([&stopSource] { stopSource.request_stop(); });

    EXPECT_FALSE(Run(false, stopSource.get_token()));

    EXPECT_THAT(m_lister.GetListedFolders(), ElementsAre(FOLDER));
    ExpectNothingChanged();
}

TEST_F(CStartupTest, shouldChangeNothingWhenTheStopComesWithAMissingFolder)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    std::stop_source stopSource;
    m_lister.SetOnListed([&stopSource] { stopSource.request_stop(); });

    EXPECT_FALSE(Run(false, stopSource.get_token()));

    EXPECT_THAT(m_lister.GetListedFolders(), ElementsAre(FOLDER));
    ExpectNothingChanged();
}

TEST_F(CStartupTest, shouldChangeNothingWhenStoppedWhileLoadingSettingsWithoutAFolder)
{
    Settings saved = MakeUsedSettings(Mode::Live);
    saved.datasetFolder.reset();
    m_settingsRepository.SetLoadResult(saved);
    std::stop_source stopSource;
    CStoppingSettingsRepository repository{m_settingsRepository, stopSource, StopTime::Load};
    CSettingsKeeper settings{repository, m_logger};
    CStartup startup{settings, m_references, m_session, {.lister = m_lister, .logger = m_logger}, false};

    EXPECT_FALSE(startup.Run(stopSource.get_token()));

    ExpectNothingChanged();
}

TEST_F(CStartupTest, shouldGoOnToItsEndWhenTheStopComesAfterTheFirstChange)
{
    m_settingsRepository.SetLoadResult(MakeUsedSettings(Mode::Live));
    SaveReferences();
    Settings withoutFolder = MakeUsedSettings(Mode::Dataset);
    withoutFolder.datasetFolder.reset();
    std::stop_source stopSource;
    CStoppingSettingsRepository repository{m_settingsRepository, stopSource, StopTime::Save};
    CSettingsKeeper settings{repository, m_logger};
    CStartup startup{settings, m_references, m_session, {.lister = m_lister, .logger = m_logger}, false};

    const std::optional<StartupOutcome> outcome = startup.Run(stopSource.get_token());

    ASSERT_TRUE(stopSource.stop_requested());
    ASSERT_TRUE(outcome);
    EXPECT_THAT(outcome->settings, Equals(withoutFolder));
    EXPECT_THAT(outcome->notices, ElementsAre(IsLastFolderMissing()));
    EXPECT_EQ(GetName(outcome->datasetReference), "files");
    EXPECT_EQ(GetName(outcome->liveReference), "camera");
    EXPECT_THAT(m_settingsRepository.GetSaves(), ElementsAre(Equals(MakeUsedSettings(Mode::Dataset)), Equals(withoutFolder)));
}
