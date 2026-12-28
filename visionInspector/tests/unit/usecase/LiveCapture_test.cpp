#include "LiveCapture.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CurrentBasis.h"
#include "FakeCameraGateway.h"
#include "FakeCaptureObserver.h"
#include "FakeCaptureStore.h"
#include "FakeClock.h"
#include "FakeLight.h"
#include "FakeLogger.h"
#include "FakeReferenceRepository.h"
#include "FakeSessionObserver.h"
#include "FakeSettingsRepository.h"
#include "ICaptureObserver.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "InspectionSession.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Notice.h"
#include "NutImage.h"
#include "NutReference.h"
#include "Reference.h"
#include "ReferenceShelf.h"
#include "SampleItems.h"
#include "SampleReference.h"
#include "SampleResults.h"
#include "Sensitivity.h"
#include "SettingsKeeper.h"
#include "StorageFailure.h"
#include "VerdictBasis.h"

using testing::Contains;
using testing::ElementsAre;
using testing::Field;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Optional;
using testing::Property;
using testing::VariantWith;

static constexpr LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 27, .iHour = 13, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540};
static const std::string FOLDER = "/captures/2026-12-27_13-03-26/12MP_2";
// Here a capture ends that overlooks the problem of a test.
static constexpr size_t FAR_NUMBER = 6;

static testing::Matcher<const std::optional<Notice>&> IsCameraNotConnected()
{
    return Optional(VariantWith<CameraNotConnected>(Field(&CameraNotConnected::sCameraName, "12MP_2")));
}

static testing::Matcher<const std::optional<Notice>&> IsImageNotArrived(size_t capturedCount)
{
    return Optional(VariantWith<ImageNotArrived>(Field(&ImageNotArrived::capturedCount, capturedCount)));
}

static testing::Matcher<const std::optional<Notice>&> IsLightNotResponding()
{
    return Optional(VariantWith<LightNotResponding>(testing::_));
}

static testing::Matcher<const std::optional<Notice>&> IsImageNotSaved(const std::filesystem::path& folder)
{
    return Optional(VariantWith<ImageNotSaved>(Field(&ImageNotSaved::folder, folder)));
}

static testing::Matcher<const std::optional<Notice>&> IsDiskSpaceLow(uint64_t availableBytes)
{
    return Optional(VariantWith<DiskSpaceLow>(Field(&DiskSpaceLow::availableBytes, availableBytes)));
}

/** @brief Read the end of a list, from the last line that equals the given one on; nothing when there is none. */
static std::vector<std::string> GetEnd(const std::vector<std::string>& lines, std::string_view firstLine)
{
    const auto found = std::ranges::find_last(lines, firstLine);
    return {found.begin(), found.end()};
}

namespace
{
/** @brief Observer that fails whenever the light changes. */
class CFailingCaptureObserver final : public ICaptureObserver
{
public:
    void OnCaptureStarted(const std::filesystem::path& /*folder*/) override
    {
    }

    void OnLightChanged(bool /*bOn*/) override
    {
        throw std::runtime_error{"unexpected"};
    }
};

/** @brief Observer that requests a stop as soon as the folder for the images exists. */
class CStoppingCaptureObserver final : public ICaptureObserver
{
public:
    /** @param stopSource Gets the request; must outlive this object. */
    explicit CStoppingCaptureObserver(std::stop_source& stopSource) noexcept
        : m_stopSource{stopSource}
    {
    }

    void OnCaptureStarted(const std::filesystem::path& /*folder*/) override
    {
        m_stopSource.request_stop();
    }

    void OnLightChanged(bool /*bOn*/) override
    {
    }

private:
    std::stop_source& m_stopSource;
};
} // namespace

/** @brief A program in the live mode without a reference, with an image of an earlier capture in its list. */
class CLiveCaptureTest : public testing::Test
{
protected:
    CLiveCaptureTest()
    {
        m_gateway.SetAnswers({.onRequest = [this](size_t /*number*/) { return m_requestResult; }, .onWait = [this](size_t number) { return GiveImage(number); }});
        m_clock.SetOnNow([this] { m_calls.emplace_back("Now"); });
        m_session.Replace({MakeItem("old.bmp", std::nullopt, OK)});
    }

    /** @brief Capture, and request a stop while the image of the given number is on its way. */
    CaptureOutcome RunUntil(size_t lastNumber)
    {
        m_lastNumber = lastNumber;
        m_stopSource = std::stop_source{};
        return m_capture.Run(m_camera, m_observer, m_stopSource.get_token());
    }

    /** @brief Capture until a problem ends it. */
    CaptureOutcome RunUntilProblem()
    {
        return RunUntil(FAR_NUMBER);
    }

    /** @brief Run code while the image of the given number is on its way, such as code that makes a fake fail from then on. */
    void DoDuringImage(size_t number, std::function<void()> action)
    {
        m_actionNumber = number;
        m_action = std::move(action);
    }

    void SetLevel(int iLevel)
    {
        m_settings.SetSensitivity(CSensitivity::FromLevel(iLevel).value());
    }

    void SetReference(const CReference& reference)
    {
        ASSERT_TRUE(m_references.Replace(Mode::Live, reference).has_value());
    }

    [[nodiscard]] std::vector<std::string> GetFileNames() const
    {
        return GetNames(m_session.GetItems());
    }

    [[nodiscard]] std::vector<std::optional<CInspectionResult>> GetResults() const
    {
        return ::GetResults(m_session.GetItems());
    }

    /** @brief Read what happened outside the program from the last time on that the light was to be turned on. */
    [[nodiscard]] std::vector<std::string> GetCallsForLastImage() const
    {
        return GetEnd(m_calls, "TurnOn");
    }

    std::vector<std::string> m_calls;
    CFakeCameraGateway m_gateway{m_calls};
    CFakeLight m_light{m_calls};
    CFakeCaptureStore m_store{m_calls};
    CFakeCaptureObserver m_observer{m_calls};
    CFakeClock m_clock{NOW};
    CFakeLogger m_logger;
    CFakeSessionObserver m_sessionObserver;
    CInspectionSession m_session{m_sessionObserver};
    CFakeReferenceRepository m_referenceRepository;
    CReferenceShelf m_references{m_referenceRepository, m_logger};
    CFakeSettingsRepository m_settingsRepository;
    CSettingsKeeper m_settings{m_settingsRepository, m_logger};
    const CCurrentBasis m_basis{Mode::Live, m_references, m_settings};
    CLiveCapture m_capture{m_session, m_basis, {.camera = m_gateway, .light = m_light, .store = m_store, .clock = m_clock, .logger = m_logger}};

    CameraDescriptor m_camera{.sSerialNumber = "SERIAL1", .sModelName = "MODEL-12", .sTableName = "12MP_2"};
    std::stop_source m_stopSource;
    std::expected<void, CameraError> m_requestResult;
    std::optional<CameraError> m_waitError; ///< Why no image comes from now on
    cv::Mat m_image;                        ///< Image that the camera gives every time; when it is empty, every image has the size from `GetSize`

private:
    std::expected<cv::Mat, CameraError> GiveImage(size_t number)
    {
        if (number == m_actionNumber)
        {
            m_action();
        }

        if (number == m_lastNumber)
        {
            m_stopSource.request_stop();
        }

        if (m_waitError)
        {
            return std::unexpected{*m_waitError};
        }

        return m_image.empty() ? cv::Mat::zeros(GetSize(number - 1), CV_8UC1) : m_image;
    }

    size_t m_lastNumber = 0;
    size_t m_actionNumber = 0;
    std::function<void()> m_action;
};

TEST_F(CLiveCaptureTest, shouldFinishEveryImageBeforeTheNextOne)
{
    static_cast<void>(RunUntil(2));

    // The folder is named after the start, not after the connecting, which can take long.
    EXPECT_THAT(m_calls, ElementsAre("Now",
                                     "GetAvailableBytes",
                                     "Connect SERIAL1 30000ms",
                                     "CreateFolder 2026-12-27_13-03-26 12MP_2",
                                     "OnCaptureStarted " + FOLDER,

                                     "GetAvailableBytes",
                                     "TurnOn",
                                     "OnLightChanged true",
                                     "Now",
                                     "RequestImage",
                                     "WaitForImage 5000ms",
                                     "TurnOff",
                                     "OnLightChanged false",
                                     "Save " + FOLDER + "/SERIAL1-1.bmp",

                                     "GetAvailableBytes",
                                     "TurnOn",
                                     "OnLightChanged true",
                                     "Now",
                                     "RequestImage",
                                     "WaitForImage 5000ms",
                                     "TurnOff",
                                     "OnLightChanged false",
                                     "Save " + FOLDER + "/SERIAL1-2.bmp",

                                     "Disconnect"));
}

TEST_F(CLiveCaptureTest, shouldListEveryImageWithItsFileItsTimeAndItsVerdictEvenWithoutAReference)
{
    const CaptureOutcome outcome = RunUntil(3);

    EXPECT_EQ(outcome.capturedCount, 3U);
    EXPECT_FALSE(outcome.notice.has_value());
    const auto isImage = [](const std::string& sName, size_t index) { return FieldsAre(std::filesystem::path{FOLDER} / sName, sName, std::nullopt, Optional(NOW), Optional(WithoutReference(index))); };
    EXPECT_THAT(m_session.GetItems(), ElementsAre(isImage("SERIAL1-1.bmp", 0), isImage("SERIAL1-2.bmp", 1), isImage("SERIAL1-3.bmp", 2)));
}

TEST_F(CLiveCaptureTest, shouldClearTheListOnceConnectedAndThenAddEachImageWithItsVerdict)
{
    std::vector<std::string> namesWhenConnected;
    m_gateway.SetOnConnected([this, &namesWhenConnected] { namesWhenConnected = GetFileNames(); });

    static_cast<void>(RunUntil(2));

    EXPECT_THAT(namesWhenConnected, ElementsAre("old.bmp"));
    const auto isAppended = [](size_t index) { return VariantWith<ItemAppendedCall>(Field(&ItemAppendedCall::item, Field(&InspectionItem::result, Optional(WithoutReference(index))))); };
    // The first call is the list that the test filled.
    EXPECT_THAT(m_sessionObserver.GetCalls(), ElementsAre(VariantWith<ListReplacedCall>(testing::_),
                                                          VariantWith<ListReplacedCall>(Field(&ListReplacedCall::items, IsEmpty())),
                                                          isAppended(0),
                                                          isAppended(1)));
}

TEST_F(CLiveCaptureTest, shouldBeginWithNumber1InANewFolderEveryTime)
{
    static_cast<void>(RunUntil(2));

    EXPECT_EQ(RunUntil(1).capturedCount, 1U);

    ASSERT_THAT(GetFileNames(), ElementsAre("SERIAL1-1.bmp"));
    EXPECT_EQ(m_session.GetItems().front().file, "/captures/2026-12-27_13-03-26-2/12MP_2/SERIAL1-1.bmp");
}

TEST_F(CLiveCaptureTest, shouldNameACameraThatIsNotInTheTableByItsModelAndSerialNumber)
{
    m_camera.sTableName.clear();

    static_cast<void>(RunUntil(1));

    EXPECT_THAT(m_calls, Contains("CreateFolder 2026-12-27_13-03-26 MODEL-12 (SERIAL1)"));
    EXPECT_THAT(m_logger.GetLines(), Contains(HasSubstr(" camera=\"MODEL-12 (SERIAL1)\" ")));
}

TEST_F(CLiveCaptureTest, shouldTouchNeitherTheCameraNorTheDiskWhenStoppedBeforehand)
{
    std::stop_source stopSource;
    stopSource.request_stop();

    const CaptureOutcome outcome = m_capture.Run(m_camera, m_observer, stopSource.get_token());

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_FALSE(outcome.notice.has_value());
    // The clock is neither.
    EXPECT_THAT(m_calls, ElementsAre("Now"));
    EXPECT_THAT(GetFileNames(), ElementsAre("old.bmp"));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] capture_started camera=12MP_2 sensitivity=5 reference="")", "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldCaptureNothingWhenStoppedWhileConnecting)
{
    m_gateway.SetOnConnect([this](const std::stop_token& /*stopToken*/) { m_stopSource.request_stop(); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes", "Connect SERIAL1 30000ms"));
    EXPECT_THAT(GetFileNames(), ElementsAre("old.bmp"));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] capture_started camera=12MP_2 sensitivity=5 reference="")", "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldDisconnectWithoutCapturingWhenTheStopComesTooLateForTheConnecting)
{
    m_gateway.SetOnConnected([this] { m_stopSource.request_stop(); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes", "Connect SERIAL1 30000ms", "Disconnect"));
    EXPECT_THAT(GetFileNames(), ElementsAre("old.bmp"));
}

TEST_F(CLiveCaptureTest, shouldCaptureNothingWhenStoppedBetweenTheFolderAndTheFirstImage)
{
    CStoppingCaptureObserver observer{m_stopSource};

    const CaptureOutcome outcome = m_capture.Run(m_camera, observer, m_stopSource.get_token());

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_FALSE(outcome.notice.has_value());
    EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes", "Connect SERIAL1 30000ms", "CreateFolder 2026-12-27_13-03-26 12MP_2", "Disconnect"));
}

TEST_F(CLiveCaptureTest, shouldKeepTheListWhenTheCameraCannotBeConnected)
{
    for (const CameraError& error : {CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "not found"}, CameraError{.kind = CameraErrorKind::Failed, .sCause = "in use"}})
    {
        SCOPED_TRACE(error.sCause);
        m_calls.clear();
        m_gateway.SetConnectResult(std::unexpected{error});

        const CaptureOutcome outcome = RunUntilProblem();

        EXPECT_EQ(outcome.capturedCount, 0U);
        EXPECT_THAT(outcome.notice, IsCameraNotConnected());
        EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes", "Connect SERIAL1 30000ms"));
        EXPECT_THAT(GetFileNames(), ElementsAre("old.bmp"));
    }

    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] capture_started camera=12MP_2 sensitivity=5 reference="")",
                                                 R"([error] camera_not_connected camera=12MP_2 cause="not found")",
                                                 "[info] capture_finished count=0",
                                                 R"([info] capture_started camera=12MP_2 sensitivity=5 reference="")",
                                                 R"([error] camera_not_connected camera=12MP_2 cause="in use")",
                                                 "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldEndWithoutAnImageWhenTheFolderCannotBeCreated)
{
    m_store.SetCreateFolderResult(std::unexpected{StorageFailure{.folder = "/captures", .sCause = "read-only"}});

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_THAT(outcome.notice, IsImageNotSaved("/captures"));
    EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes", "Connect SERIAL1 30000ms", "CreateFolder 2026-12-27_13-03-26 12MP_2", "Disconnect"));
    // The list is cleared before the folder is created.
    EXPECT_THAT(GetFileNames(), IsEmpty());
    EXPECT_THAT(m_logger.GetLines(), Contains("[error] image_not_saved folder=/captures cause=read-only"));
}

TEST_F(CLiveCaptureTest, shouldEndWhenAnImageDoesNotArriveOrCannotBeUsed)
{
    for (const CameraError& error : {CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "late"}, CameraError{.kind = CameraErrorKind::Failed, .sCause = "incomplete"}})
    {
        SCOPED_TRACE(error.sCause);
        m_waitError.reset();
        DoDuringImage(3, [this, &error] { m_waitError = error; });

        const CaptureOutcome outcome = RunUntilProblem();

        EXPECT_EQ(outcome.capturedCount, 2U);
        EXPECT_THAT(outcome.notice, IsImageNotArrived(2));
        EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "OnLightChanged true", "Now", "RequestImage", "WaitForImage 5000ms", "TurnOff", "OnLightChanged false", "Disconnect"));
        EXPECT_THAT(GetFileNames(), ElementsAre("SERIAL1-1.bmp", "SERIAL1-2.bmp"));
        EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] light_on number=3"), ElementsAre("[info] light_on number=3",
                                                                                         "[info] image_requested number=3",
                                                                                         "[error] image_not_arrived captured_count=2 cause=" + error.sCause,
                                                                                         "[info] light_off number=3",
                                                                                         "[info] capture_finished count=2"));
    }
}

TEST_F(CLiveCaptureTest, shouldNotWaitForAnImageThatCannotBeRequested)
{
    DoDuringImage(1, [this] { m_requestResult = std::unexpected{CameraError{.kind = CameraErrorKind::Failed, .sCause = "refused"}}; });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 1U);
    EXPECT_THAT(outcome.notice, IsImageNotArrived(1));
    EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "OnLightChanged true", "Now", "RequestImage", "TurnOff", "OnLightChanged false", "Disconnect"));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] light_on number=2"), ElementsAre("[info] light_on number=2",
                                                                                     "[error] image_not_arrived captured_count=1 cause=refused",
                                                                                     "[info] light_off number=2",
                                                                                     "[info] capture_finished count=1"));
}

TEST_F(CLiveCaptureTest, shouldNotCaptureInTheDark)
{
    DoDuringImage(2, [this] { m_light.SetTurnOnResult(std::unexpected{"port closed"}); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 2U);
    EXPECT_THAT(outcome.notice, IsLightNotResponding());
    EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "Disconnect"));
    EXPECT_THAT(GetFileNames(), ElementsAre("SERIAL1-1.bmp", "SERIAL1-2.bmp"));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] light_off number=2"), ElementsAre("[info] light_off number=2",
                                                                                      R"([error] light_not_responding cause="port closed")",
                                                                                      "[info] capture_finished count=2"));
}

TEST_F(CLiveCaptureTest, shouldKeepTheImageBeforeItEndsBecauseTheLightStaysOn)
{
    DoDuringImage(2, [this] { m_light.SetTurnOffResult(std::unexpected{"port closed"}); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 2U);
    EXPECT_THAT(outcome.notice, IsLightNotResponding());
    EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "OnLightChanged true", "Now", "RequestImage", "WaitForImage 5000ms", "TurnOff", "Save " + FOLDER + "/SERIAL1-2.bmp", "Disconnect"));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1)));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] image_received number=2"), ElementsAre("[info] image_received number=2",
                                                                                           R"([error] light_not_responding cause="port closed")",
                                                                                           "[info] capture_finished count=2"));
}

TEST_F(CLiveCaptureTest, shouldNotListAnImageThatCannotBeSaved)
{
    DoDuringImage(2, [this] { m_store.SetSaveResult(std::unexpected{StorageFailure{.folder = FOLDER, .sCause = "disk full"}}); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 1U);
    EXPECT_THAT(outcome.notice, IsImageNotSaved(FOLDER));
    EXPECT_THAT(GetEnd(m_calls, "Save " + FOLDER + "/SERIAL1-2.bmp"), ElementsAre("Save " + FOLDER + "/SERIAL1-2.bmp", "Disconnect"));
    EXPECT_THAT(GetFileNames(), ElementsAre("SERIAL1-1.bmp"));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] light_off number=2"), ElementsAre("[info] light_off number=2",
                                                                                      "[error] image_not_saved folder=" + FOLDER + " cause=\"disk full\"",
                                                                                      "[info] capture_finished count=1"));
}

TEST_F(CLiveCaptureTest, shouldTellAboutTheLightWhenItStaysOnAfterAnImageThatDidNotArrive)
{
    m_waitError = CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "late"};
    m_light.SetTurnOffResult(std::unexpected{"port closed"});

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_THAT(outcome.notice, IsLightNotResponding());
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] image_requested number=1"), ElementsAre("[info] image_requested number=1",
                                                                                            "[error] image_not_arrived captured_count=0 cause=late",
                                                                                            R"([error] light_not_responding cause="port closed")",
                                                                                            "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldTellAboutTheDiskWhenTheImageCannotBeSavedAfterTheLightStaysOn)
{
    m_light.SetTurnOffResult(std::unexpected{"port closed"});
    m_store.SetSaveResult(std::unexpected{StorageFailure{.folder = "/captures", .sCause = "read-only"}});

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_THAT(outcome.notice, IsImageNotSaved("/captures"));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] image_received number=1"), ElementsAre("[info] image_received number=1",
                                                                                           R"([error] light_not_responding cause="port closed")",
                                                                                           "[error] image_not_saved folder=/captures cause=read-only",
                                                                                           "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldCaptureWithExactlyEnoughSpaceOnTheDisk)
{
    m_store.SetAvailableBytes(100'000'000'000ULL);

    const CaptureOutcome outcome = RunUntil(2);

    EXPECT_EQ(outcome.capturedCount, 2U);
    EXPECT_FALSE(outcome.notice.has_value());
}

TEST_F(CLiveCaptureTest, shouldNotConnectWhenTheSpaceOnTheDiskIsOneByteTooSmall)
{
    m_store.SetAvailableBytes(99'999'999'999ULL);

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 0U);
    EXPECT_THAT(outcome.notice, IsDiskSpaceLow(99'999'999'999ULL));
    EXPECT_THAT(m_calls, ElementsAre("Now", "GetAvailableBytes"));
    EXPECT_THAT(GetFileNames(), ElementsAre("old.bmp"));
    EXPECT_THAT(m_logger.GetLines(), ElementsAre(R"([info] capture_started camera=12MP_2 sensitivity=5 reference="")",
                                                 R"([error] disk_space_low available_bytes=99999999999 cause="less than 100000000000 bytes")",
                                                 "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldFinishTheImageInProgressWhenTheSpaceOnTheDiskBecomesTooSmall)
{
    DoDuringImage(2, [this] { m_store.SetAvailableBytes(99'999'999'999ULL); });

    const CaptureOutcome outcome = RunUntilProblem();

    EXPECT_EQ(outcome.capturedCount, 2U);
    EXPECT_THAT(outcome.notice, IsDiskSpaceLow(99'999'999'999ULL));
    EXPECT_THAT(GetEnd(m_calls, "Save " + FOLDER + "/SERIAL1-2.bmp"), ElementsAre("Save " + FOLDER + "/SERIAL1-2.bmp", "GetAvailableBytes", "Disconnect"));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0), WithoutReference(1)));
}

TEST_F(CLiveCaptureTest, shouldLogFourStepsOfEveryImage)
{
    SetReference(MakeSampleReference("너트"));
    SetLevel(7);

    static_cast<void>(RunUntil(2));

    EXPECT_THAT(m_logger.GetLines(), ElementsAre("[info] capture_started camera=12MP_2 sensitivity=7 reference=너트",
                                                 "[info] light_on number=1",
                                                 "[info] image_requested number=1",
                                                 "[info] image_received number=1",
                                                 "[info] light_off number=1",
                                                 "[info] light_on number=2",
                                                 "[info] image_requested number=2",
                                                 "[info] image_received number=2",
                                                 "[info] light_off number=2",
                                                 "[info] capture_finished count=2"));
}

TEST_F(CLiveCaptureTest, shouldJudgeEveryImageWithTheBasisThatItStartedWith)
{
    // Its spot is OK at the lowest sensitivity and NG at the highest one.
    NutImage nut = DescribeNut();
    nut.stains = {{.center = {155.0, 0.0}, .radius = 1.65}};
    m_image = DrawNutImage(nut);
    SetReference(MakeNutReference());
    const auto isNg = Optional(Property(&CInspectionResult::GetVerdict, Verdict::Ng));
    SetLevel(CSensitivity::HIGHEST);
    static_cast<void>(RunUntil(1));
    ASSERT_THAT(GetResults(), ElementsAre(isNg));

    SetLevel(CSensitivity::LOWEST);
    const VerdictBasis firstBasis = m_basis.Get();
    DoDuringImage(1, [this] {
        SetLevel(CSensitivity::HIGHEST);
        SetReference(MakeSampleReference("new"));
    });
    static_cast<void>(RunUntil(2));

    const CInspectionResult ok = CInspectionResult::Ok(m_image.size());
    EXPECT_THAT(GetResults(), ElementsAre(ok, ok));
    EXPECT_EQ(m_session.GetBasis(), firstBasis);
}

TEST_F(CLiveCaptureTest, shouldLetGoOfEveryImageBeforeTheNextOneArrives)
{
    // Counts who still has the pixels of the image before, which this test has as well.
    cv::Mat lastImage;
    std::vector<int> ownerCounts;
    m_gateway.SetAnswers({.onWait = [this, &lastImage, &ownerCounts](size_t number) {
        if (number > 1)
        {
            ownerCounts.push_back(lastImage.u->refcount);
        }

        if (number == 3)
        {
            m_stopSource.request_stop();
        }

        lastImage = cv::Mat::zeros(IMAGE_SIZE, CV_8UC1);
        return lastImage;
    }});

    static_cast<void>(RunUntilProblem());

    EXPECT_THAT(ownerCounts, ElementsAre(1, 1));
}

TEST_F(CLiveCaptureTest, shouldTurnTheLightOffAndDisconnectWhenAnExceptionEndsIt)
{
    DoDuringImage(2, [] { throw std::runtime_error{"unexpected"}; });

    EXPECT_THROW(static_cast<void>(RunUntilProblem()), std::runtime_error);

    EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "OnLightChanged true", "Now", "RequestImage", "WaitForImage 5000ms", "TurnOff", "OnLightChanged false", "Disconnect"));
    EXPECT_THAT(GetResults(), ElementsAre(WithoutReference(0)));
    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] image_requested number=2"), ElementsAre("[info] image_requested number=2",
                                                                                            "[info] light_off number=2",
                                                                                            "[info] capture_finished count=1"));
}

TEST_F(CLiveCaptureTest, shouldLogThatTheLightStaysOnWhenAnExceptionEndsIt)
{
    m_light.SetTurnOffResult(std::unexpected{"port closed"});
    DoDuringImage(1, [] { throw std::runtime_error{"unexpected"}; });

    EXPECT_THROW(static_cast<void>(RunUntilProblem()), std::runtime_error);

    EXPECT_THAT(GetEnd(m_logger.GetLines(), "[info] image_requested number=1"), ElementsAre("[info] image_requested number=1",
                                                                                            R"([error] light_not_responding cause="port closed")",
                                                                                            "[info] capture_finished count=0"));
}

TEST_F(CLiveCaptureTest, shouldDisconnectWhenAnExceptionEndsTheSaving)
{
    m_store.SetOnSave([](const cv::Mat& /*image*/) { throw std::runtime_error{"unexpected"}; });

    EXPECT_THROW(static_cast<void>(RunUntilProblem()), std::runtime_error);

    EXPECT_THAT(GetEnd(m_calls, "TurnOff"), ElementsAre("TurnOff", "OnLightChanged false", "Save " + FOLDER + "/SERIAL1-1.bmp", "Disconnect"));
    EXPECT_THAT(GetFileNames(), IsEmpty());
}

TEST_F(CLiveCaptureTest, shouldTurnTheLightOffEvenWhenNobodyCanBeToldAboutIt)
{
    CFailingCaptureObserver observer;

    EXPECT_THROW(static_cast<void>(m_capture.Run(m_camera, observer, {})), std::runtime_error);

    EXPECT_THAT(GetCallsForLastImage(), ElementsAre("TurnOn", "TurnOff", "Disconnect"));
}
