#include "CameraSearch.h"

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "FakeCameraGateway.h"
#include "FakeLogger.h"
#include "ICameraGateway.h"
#include "IConnectedCamera.h"
#include "Notice.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::Optional;
using testing::VariantWith;

static const CameraDescriptor TABLE_2{.sSerialNumber = "SERIAL9", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
static const CameraDescriptor TABLE_10{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_10"};
static const CameraDescriptor OTHER_5{.sSerialNumber = "SERIAL5", .sModelName = "MODEL-5", .sTableName = ""};
static const CameraDescriptor OTHER_40{.sSerialNumber = "SERIAL40", .sModelName = "MODEL-5", .sTableName = ""};

/** @brief A network whose search is over just before a stop is requested. */
class CLateStopGateway final : public ICameraGateway
{
public:
    /**
     * @param gateway Does the work; must outlive this object.
     * @param stopSource Gets the stop at the end of every search; must outlive this object.
     */
    CLateStopGateway(ICameraGateway& gateway, std::stop_source& stopSource)
        : m_gateway{gateway},
          m_stopSource{stopSource}
    {
    }

    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override
    {
        std::expected<std::vector<CameraDescriptor>, CameraError> result = m_gateway.Find(timeout, std::move(stopToken));
        m_stopSource.request_stop();
        return result;
    }

    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override
    {
        return m_gateway.Connect(camera, timeout, std::move(stopToken));
    }

private:
    ICameraGateway& m_gateway;
    std::stop_source& m_stopSource;
};

/** @brief A network without cameras, until a test adds some. */
class CCameraSearchTest : public testing::Test
{
protected:
    /** @brief Search while the network gives an error, and check that a person is told that there is no camera. */
    void ExpectNotFound(const CameraError& error)
    {
        m_gateway.SetFindResult(std::unexpected{error});
        ExpectNotFound(m_search.Run(TABLE_2.sSerialNumber, {}));
    }

    /** @brief Check that there is nothing to choose from and that a person is told so. */
    static void ExpectNotFound(const CameraSearchOutcome& outcome)
    {
        EXPECT_THAT(outcome.cameras, IsEmpty());
        EXPECT_FALSE(outcome.selectedIndex.has_value());
        EXPECT_THAT(outcome.notice, Optional(VariantWith<CameraNotFound>(testing::_)));
    }

    /** @brief Check that a stop left no trace: no camera, no notice and no line in the log. */
    void ExpectStopped(const CameraSearchOutcome& outcome) const
    {
        EXPECT_THAT(outcome.cameras, IsEmpty());
        EXPECT_FALSE(outcome.selectedIndex.has_value());
        EXPECT_FALSE(outcome.notice.has_value());
        EXPECT_THAT(m_logger.GetLines(), IsEmpty());
    }

    std::vector<std::string> m_calls;
    CFakeCameraGateway m_gateway{m_calls};
    CFakeLogger m_logger;
    CCameraSearch m_search{m_gateway, m_logger};
};

TEST_F(CCameraSearchTest, shouldPutTheCamerasInTheOrderOfTheirNames)
{
    m_gateway.SetFindResult({{OTHER_40, TABLE_10, OTHER_5, TABLE_2}});

    const CameraSearchOutcome outcome = m_search.Run(std::nullopt, {});

    EXPECT_THAT(outcome.cameras, ElementsAre(TABLE_2, TABLE_10, OTHER_5, OTHER_40));
    EXPECT_FALSE(outcome.notice.has_value());
}

TEST_F(CCameraSearchTest, shouldListACameraOnceWhenItIsFoundMoreThanOnce)
{
    m_gateway.SetFindResult({{TABLE_10, TABLE_2, TABLE_10, OTHER_5, TABLE_2, TABLE_10}});

    EXPECT_THAT(m_search.Run(std::nullopt, {}).cameras, ElementsAre(TABLE_2, TABLE_10, OTHER_5));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] cameras_found count=3"));
}

TEST_F(CCameraSearchTest, shouldPutCamerasThatShareANameInTheOrderOfTheirSerialNumbers)
{
    const CameraDescriptor sameName{.sSerialNumber = "SERIAL3", .sModelName = TABLE_2.sModelName, .sTableName = TABLE_2.sTableName};
    m_gateway.SetFindResult({{TABLE_2, sameName, TABLE_2}});

    EXPECT_THAT(m_search.Run(std::nullopt, {}).cameras, ElementsAre(sameName, TABLE_2));
}

TEST_F(CCameraSearchTest, shouldSelectTheCameraThatWasUsedLast)
{
    m_gateway.SetFindResult({{OTHER_5, TABLE_10, TABLE_2}});

    EXPECT_EQ(m_search.Run(TABLE_2.sSerialNumber, {}).selectedIndex, 0U);
    EXPECT_EQ(m_search.Run(TABLE_10.sSerialNumber, {}).selectedIndex, 1U);
    EXPECT_EQ(m_search.Run(OTHER_5.sSerialNumber, {}).selectedIndex, 2U);
}

TEST_F(CCameraSearchTest, shouldSelectTheFirstCameraWhenTheLastOneIsNotFound)
{
    m_gateway.SetFindResult({{OTHER_5, TABLE_10}});

    EXPECT_EQ(m_search.Run(TABLE_2.sSerialNumber, {}).selectedIndex, 0U);
}

TEST_F(CCameraSearchTest, shouldSelectTheFirstCameraWhenNoneWasUsedBefore)
{
    m_gateway.SetFindResult({{OTHER_5, TABLE_10}});

    EXPECT_EQ(m_search.Run(std::nullopt, {}).selectedIndex, 0U);
}

TEST_F(CCameraSearchTest, shouldLogHowManyCamerasWereFound)
{
    m_gateway.SetFindResult({{TABLE_2}});

    EXPECT_THAT(m_search.Run(std::nullopt, {}).cameras, ElementsAre(TABLE_2));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] cameras_found count=1"));
}

TEST_F(CCameraSearchTest, shouldTellWhenThereIsNoCamera)
{
    ExpectNotFound(m_search.Run(TABLE_2.sSerialNumber, {}));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([error] camera_not_found cause="no camera on the network")"));
}

TEST_F(CCameraSearchTest, shouldTellWhenTheSearchTakesTooLong)
{
    ExpectNotFound({.kind = CameraErrorKind::TimedOut, .sCause = "one network did not answer"});

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([error] camera_not_found cause="the search did not end within 30 seconds: one network did not answer")"));
}

TEST_F(CCameraSearchTest, shouldTellWhenTheSearchFails)
{
    ExpectNotFound({.kind = CameraErrorKind::Failed, .sCause = "the driver is missing"});

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([error] camera_not_found cause="the search failed: the driver is missing")"));
}

TEST_F(CCameraSearchTest, shouldSearchOnceForThirtySeconds)
{
    ExpectNotFound(m_search.Run(std::nullopt, {}));

    EXPECT_THAT(m_calls, ElementsAre("Find 30000ms"));
}

TEST_F(CCameraSearchTest, shouldNotEvenSearchWhenStoppedBefore)
{
    m_gateway.SetFindResult({{TABLE_2}});
    std::stop_source stopSource;
    stopSource.request_stop();

    ExpectStopped(m_search.Run(TABLE_2.sSerialNumber, stopSource.get_token()));

    EXPECT_THAT(m_calls, IsEmpty());
}

TEST_F(CCameraSearchTest, shouldTellNothingWhenStoppedDuringTheSearch)
{
    m_gateway.SetFindResult({{TABLE_2}});
    std::stop_source stopSource;
    m_gateway.SetOnFind([&stopSource](const std::stop_token& stopToken) {
        stopSource.request_stop();
        EXPECT_TRUE(stopToken.stop_requested());
    });

    ExpectStopped(m_search.Run(TABLE_2.sSerialNumber, stopSource.get_token()));

    EXPECT_THAT(m_calls, ElementsAre("Find 30000ms"));
}

TEST_F(CCameraSearchTest, shouldTellNothingWhenStoppedAtTheEndOfTheSearch)
{
    m_gateway.SetFindResult({{TABLE_2}});
    std::stop_source stopSource;
    CLateStopGateway gateway{m_gateway, stopSource};
    CCameraSearch search{gateway, m_logger};

    ExpectStopped(search.Run(TABLE_2.sSerialNumber, stopSource.get_token()));
}
