#include "ReferenceShelf.h"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Reference.h"
#include "ReferenceInfo.h"
#include "SampleReference.h"

using testing::ElementsAre;
using testing::IsEmpty;

/** @brief Name a reference, so that a failed test shows which one it is. */
static std::string GetName(const std::shared_ptr<const CReference>& pReference)
{
    return pReference ? pReference->GetData().sName : "(none)";
}

class CReferenceShelfTest : public testing::Test
{
protected:
    /** @brief Use a new reference that can be saved. */
    void Replace(Mode mode, const std::string& sName)
    {
        ASSERT_TRUE(m_shelf.Replace(mode, MakeSampleReference(sName)));
    }

    CFakeReferenceRepository m_repository;
    CFakeLogger m_logger;
    CReferenceShelf m_shelf{m_repository, m_logger};
};

TEST_F(CReferenceShelfTest, shouldHaveNoReferenceAtFirst)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        EXPECT_EQ(m_shelf.Get(mode), nullptr);
        EXPECT_FALSE(m_shelf.GetInfo(mode));
    }
}

TEST_F(CReferenceShelfTest, shouldLoadTheReferenceOfEachMode)
{
    m_repository.SetLoadResult(Mode::Dataset, MakeSampleReference("files"));
    m_repository.SetLoadResult(Mode::Live, MakeSampleReference("camera"));

    EXPECT_TRUE(m_shelf.Load(Mode::Live));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "(none)");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Live)), "camera");

    EXPECT_TRUE(m_shelf.Load(Mode::Dataset));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "files");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Live)), "camera");
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CReferenceShelfTest, shouldNotReportAProblemWhenNoReferenceWasSaved)
{
    EXPECT_TRUE(m_shelf.Load(Mode::Dataset));

    EXPECT_EQ(m_shelf.Get(Mode::Dataset), nullptr);
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CReferenceShelfTest, shouldReplaceOnlyTheReferenceOfTheMode)
{
    Replace(Mode::Dataset, "files");
    EXPECT_EQ(m_shelf.Get(Mode::Live), nullptr);

    Replace(Mode::Live, "camera");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "files");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Live)), "camera");

    Replace(Mode::Dataset, "new files");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "new files");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Live)), "camera");
}

TEST_F(CReferenceShelfTest, shouldSaveTheNewReferenceForItsMode)
{
    Replace(Mode::Live, "camera");

    const std::vector<SavedReference> saves = m_repository.GetSaves();
    ASSERT_EQ(saves.size(), 1);
    EXPECT_EQ(saves[0].mode, Mode::Live);
    EXPECT_EQ(saves[0].reference.GetData().sName, "camera");
}

TEST_F(CReferenceShelfTest, shouldTellTheNameTheImageCountAndTheTimeOfEachReference)
{
    const LocalTime datasetTime{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 15, .iUtcOffsetMinutes = 540};
    ReferenceData datasetData = MakeSampleReferenceData("files");
    datasetData.iImageCount = 57;
    datasetData.createdAt = datasetTime;
    const LocalTime liveTime{.iYear = 2027, .iMonth = 1, .iDay = 3, .iHour = 18, .iMinute = 5, .iSecond = 0, .iUtcOffsetMinutes = -60};
    ReferenceData liveData = MakeSampleReferenceData("camera");
    liveData.iImageCount = 40;
    liveData.createdAt = liveTime;
    ASSERT_TRUE(m_shelf.Replace(Mode::Dataset, CReference::Create(datasetData).value()));
    ASSERT_TRUE(m_shelf.Replace(Mode::Live, CReference::Create(liveData).value()));

    const std::optional<ReferenceInfo> datasetInfo = m_shelf.GetInfo(Mode::Dataset);
    ASSERT_TRUE(datasetInfo);
    EXPECT_EQ(datasetInfo->sName, "files");
    EXPECT_EQ(datasetInfo->iImageCount, 57);
    EXPECT_EQ(datasetInfo->createdAt, datasetTime);

    const std::optional<ReferenceInfo> liveInfo = m_shelf.GetInfo(Mode::Live);
    ASSERT_TRUE(liveInfo);
    EXPECT_EQ(liveInfo->sName, "camera");
    EXPECT_EQ(liveInfo->iImageCount, 40);
    EXPECT_EQ(liveInfo->createdAt, liveTime);
}

TEST_F(CReferenceShelfTest, shouldKeepTheReferenceBeforeWhenTheNewOneCannotBeSaved)
{
    Replace(Mode::Dataset, "before");
    const std::shared_ptr<const CReference> pBefore = m_shelf.Get(Mode::Dataset);
    m_repository.SetSaveResult(std::unexpected{"disk full"});

    const std::expected<void, std::string> replaced = m_shelf.Replace(Mode::Dataset, MakeSampleReference("after"));

    ASSERT_FALSE(replaced);
    EXPECT_EQ(replaced.error(), "disk full");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "before");
    EXPECT_EQ(m_shelf.Get(Mode::Dataset), pBefore);
    // The caller knows what it was making, so it logs the problem.
    EXPECT_THAT(m_logger.GetLines(), IsEmpty());
}

TEST_F(CReferenceShelfTest, shouldStayWithoutAReferenceWhenTheFirstOneCannotBeSaved)
{
    m_repository.SetSaveResult(std::unexpected{"disk full"});

    EXPECT_FALSE(m_shelf.Replace(Mode::Live, MakeSampleReference("camera")));

    EXPECT_EQ(m_shelf.Get(Mode::Live), nullptr);
}

TEST_F(CReferenceShelfTest, shouldHaveNoReferenceOnlyInTheModeWhoseFileCannotBeRead)
{
    m_repository.SetLoadResult(Mode::Dataset, std::unexpected{"not_gzip"});
    m_repository.SetLoadResult(Mode::Live, MakeSampleReference("camera"));

    EXPECT_FALSE(m_shelf.Load(Mode::Dataset));
    EXPECT_TRUE(m_shelf.Load(Mode::Live));

    EXPECT_EQ(m_shelf.Get(Mode::Dataset), nullptr);
    EXPECT_FALSE(m_shelf.GetInfo(Mode::Dataset));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Live)), "camera");
    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[warning] reference_unreadable mode=dataset cause=not_gzip"));
}

TEST_F(CReferenceShelfTest, shouldKeepTheOtherReferenceWhenAFileCannotBeRead)
{
    m_repository.SetLoadResult(Mode::Dataset, MakeSampleReference("files"));
    m_repository.SetLoadResult(Mode::Live, std::unexpected{"no format"});

    EXPECT_TRUE(m_shelf.Load(Mode::Dataset));
    EXPECT_FALSE(m_shelf.Load(Mode::Live));

    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "files");
    EXPECT_EQ(m_shelf.Get(Mode::Live), nullptr);
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([warning] reference_unreadable mode=live cause="no format")"));
}

TEST_F(CReferenceShelfTest, shouldNotKeepTheReferenceBeforeWhenLoadingGivesNone)
{
    Replace(Mode::Dataset, "files");
    m_repository.SetLoadResult(Mode::Dataset, std::unexpected{"not_gzip"});
    EXPECT_FALSE(m_shelf.Load(Mode::Dataset));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "(none)");

    Replace(Mode::Dataset, "files");
    m_repository.SetLoadResult(Mode::Dataset, std::nullopt);
    EXPECT_TRUE(m_shelf.Load(Mode::Dataset));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "(none)");
}

// The verdicts of a list have the same basis only when the reference is the same object.
TEST_F(CReferenceShelfTest, shouldGiveTheSameObjectUntilTheReferenceIsReplaced)
{
    Replace(Mode::Dataset, "files");
    const std::shared_ptr<const CReference> pFirst = m_shelf.Get(Mode::Dataset);
    ASSERT_NE(pFirst, nullptr);
    EXPECT_EQ(m_shelf.Get(Mode::Dataset), pFirst);

    Replace(Mode::Dataset, "files");
    EXPECT_NE(m_shelf.Get(Mode::Dataset), pFirst);
}

TEST_F(CReferenceShelfTest, shouldLeaveAReferenceInUseAsItIsWhenAnotherTakesItsPlace)
{
    Replace(Mode::Dataset, "in use");
    const std::shared_ptr<const CReference> pInUse = m_shelf.Get(Mode::Dataset);

    Replace(Mode::Dataset, "next");
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "next");
    EXPECT_EQ(GetName(pInUse), "in use");

    m_repository.SetLoadResult(Mode::Dataset, MakeSampleReference("loaded"));
    EXPECT_TRUE(m_shelf.Load(Mode::Dataset));
    EXPECT_EQ(GetName(m_shelf.Get(Mode::Dataset)), "loaded");
    EXPECT_EQ(GetName(pInUse), "in use");
}
