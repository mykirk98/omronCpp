#include "InspectionLog.h"

#include <memory>
#include <stdexcept>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "LogEvent.h"
#include "Reference.h"
#include "SampleReference.h"
#include "Sensitivity.h"
#include "VerdictBasis.h"

using testing::ElementsAre;

TEST(InspectionLogTest, shouldLogTheStartAtOnceAndTheEndWhenItGoesAway)
{
    CFakeLogger logger;
    const VerdictBasis basis{.pReference = std::make_shared<const CReference>(MakeSampleReference("너트")), .sensitivity = CSensitivity::FromLevel(7).value()};

    {
        CInspectionLog log{logger, "capture", {.key = "camera", .sValue = "12MP_2"}, basis};
        log.CountImage();
        log.CountImage();
        EXPECT_THAT(logger.GetLines(), ElementsAre("[info] capture_started camera=12MP_2 sensitivity=7 reference=너트"));
    }

    EXPECT_THAT(logger.GetLines(), ElementsAre("[info] capture_started camera=12MP_2 sensitivity=7 reference=너트", "[info] capture_finished count=2"));
}

TEST(InspectionLogTest, shouldLogTheEndWhenAnExceptionPassesIt)
{
    CFakeLogger logger;
    const auto failAfterOneImage = [&logger] {
        CInspectionLog log{logger, "reinspection", {.key = "image_count", .sValue = "3"}, VerdictBasis{}};
        log.CountImage();
        throw std::runtime_error{"unexpected"};
    };

    EXPECT_THROW(failAfterOneImage(), std::runtime_error);

    EXPECT_THAT(logger.GetLines(), ElementsAre(R"([info] reinspection_started image_count=3 sensitivity=5 reference="")", "[info] reinspection_finished count=1"));
}
