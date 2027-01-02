#include "SetCapture.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <future>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraSettings.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNoticeObserver.h"
#include "FakeCaptureStore.h"
#include "FakeLiveCamera.h"
#include "FakeSetListObserver.h"
#include "FakeSetRecordWriter.h"
#include "IClock.h"
#include "LocalTime.h"
#include "Notice.h"
#include "StorageFailure.h"
#include "SyncSet.h"
#include "WaitUntil.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::_;
using testing::AllOf;
using testing::Contains;
using testing::Each;
using testing::ElementsAre;
using testing::FieldsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::Matcher;
using testing::Not;
using testing::Optional;
using testing::SizeIs;
using testing::StartsWith;
using testing::VariantWith;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};
static constexpr milliseconds A_MOMENT{20}; // In which another thread gets as far as it can.
static constexpr int64_t NS_PER_US = 1'000;
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused by the test"};
static const LocalTime NOW{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 412};
static const std::filesystem::path FOLDER{"/captures/2026-12-29_14-03-26"};

// The ports of SERIAL1 to SERIAL5 and of the others, and when their cameras start to expose for the first signal, as CFakeCameraNetwork has them.
static const std::string FIRST_PORT_ID{"adapter-b"};
static const std::string SECOND_PORT_ID{"adapter-a"};
static constexpr int64_t FIRST_PORT_START_NS = 1'798'900'123'456'789'012;
static constexpr int64_t SECOND_PORT_START_NS = 1'700'000'987'654'321'098;

/** @brief A clock that shows the time that a test set last. */
class CSettableClock final : public IClock
{
public:
    /**
     * @brief Set what the clock shows from now on.
     * @param now Time to show.
     */
    void Set(const LocalTime& now)
    {
        const std::scoped_lock lock{m_mutex};
        m_now = now;
    }

    /**
     * @brief Set how long it takes to read the clock from now on.
     * @param readTime Time that everybody who reads it really waits.
     */
    void SetReadTime(milliseconds readTime)
    {
        const std::scoped_lock lock{m_mutex};
        m_readTime = readTime;
    }

    [[nodiscard]] LocalTime Now() const override
    {
        const std::scoped_lock lock{m_mutex};
        std::this_thread::sleep_for(m_readTime);
        return m_now;
    }

private:
    mutable std::mutex m_mutex;
    LocalTime m_now = NOW;
    milliseconds m_readTime{0};
};

static Matcher<std::optional<CameraNotice>> IsNotArrived(size_t setNumber, const std::vector<std::string>& cameraNames, size_t savedCount)
{
    return Optional(VariantWith<SetImageNotArrived>(FieldsAre(setNumber, cameraNames, savedCount)));
}

static Matcher<std::optional<CameraNotice>> IsNotSaved(size_t setNumber, const std::filesystem::path& folder)
{
    return Optional(VariantWith<SetNotSaved>(FieldsAre(setNumber, folder)));
}

static Matcher<std::optional<CameraNotice>> IsNotCaptured()
{
    return Optional(VariantWith<SetNotCaptured>(_));
}

/** @brief Pick the lines that start with a text. */
static std::vector<std::string> Filter(const std::vector<std::string>& lines, std::string_view start)
{
    std::vector<std::string> found;
    std::ranges::copy_if(lines, std::back_inserter(found), [start](const std::string& sLine) { return sLine.starts_with(start); });
    return found;
}

/** @brief The nine cameras, which were found and none of which is connected at first. `SERIAL1`, `SERIAL2` and `SERIAL3` have the names `1MP_1`, `1MP_2` and `5MP_1` and are on port 1, and `SERIAL6` and `SERIAL7` have the names `12MP_1` and `12MP_2` and are on port 2. */
class CSetCaptureTest : public testing::Test
{
protected:
    void Connect(std::initializer_list<std::string> serialNumbers)
    {
        for (const std::string& sSerialNumber : serialNumbers)
        {
            m_connected.Connect(sSerialNumber, START);
        }
    }

    /** @brief Request a set, which has to work, and capture it. */
    void CaptureSet()
    {
        ASSERT_TRUE(m_capture.Request());
        m_capture.Run(START);
    }

    [[nodiscard]] CFakeLiveCamera& GetCamera(const std::string& sSerialNumber)
    {
        return m_connected.GetCamera(sSerialNumber);
    }

    /** @brief Let a camera refuse to wait for a signal, while it still shoots in every other way. */
    void RefuseSignals(const std::string& sSerialNumber)
    {
        CFakeLiveCamera& camera = GetCamera(sSerialNumber);
        camera.SetOnShoot([&camera](ShootingMode mode) {
            camera.SetTaskResult(CameraTask::Shoot, mode == ShootingMode::OnSignal ? std::expected<void, CameraError>{std::unexpect, REFUSED} : std::expected<void, CameraError>{});
        });
    }

    /** @brief Let an exception out whenever a camera changes to a mode. */
    void ThrowOnShoot(const std::string& sSerialNumber, ShootingMode failing, const std::string& sWhat)
    {
        GetCamera(sSerialNumber).SetOnShoot([failing, sWhat](ShootingMode mode) {
            if (mode == failing)
            {
                throw std::runtime_error{sWhat};
            }
        });
    }

    /** @brief Keep some images from being saved, counted from 1 in the order of all images from now on. */
    void RefuseSaves(const std::set<int>& refused)
    {
        m_store.SetOnSave([this, refused, iSave = 0](const cv::Mat&) mutable {
            ++iSave;
            m_store.SetSaveResult(refused.contains(iSave) ? std::expected<void, StorageFailure>{std::unexpect, StorageFailure{.folder = std::format("/full/{}", iSave), .sCause = std::format("no space for image {}", iSave)}} : std::expected<void, StorageFailure>{});
        });
    }

    /** @brief Tell which modes a camera was told to shoot in since it was connected. */
    [[nodiscard]] std::vector<std::string> GetShoots(const std::string& sSerialNumber)
    {
        return Filter(GetCamera(sSerialNumber).GetCalls(), "Shoot");
    }

    /** @brief Tell how long each image of a camera was waited for. */
    [[nodiscard]] std::vector<std::string> GetWaits(const std::string& sSerialNumber)
    {
        return Filter(GetCamera(sSerialNumber).GetCalls(), "WaitForImage");
    }

    /** @brief Tell which images were saved, or tried to be. */
    [[nodiscard]] std::vector<std::string> GetSaves() const
    {
        return Filter(m_storeCalls, "Save");
    }

    [[nodiscard]] std::vector<std::string> GetSignals()
    {
        return Filter(m_connected.GetNetwork().GetCalls(), "SendSignals");
    }

    /** @brief Tell what the log has about sets that went well. */
    [[nodiscard]] std::vector<std::string> GetSetLines()
    {
        return Filter(m_connected.GetLogger().GetLines(), "[info] set_");
    }

    /** @brief Expect that the last capture is over and that its cameras send images and can be used again. */
    void ExpectOver(std::initializer_list<std::string> serialNumbers)
    {
        ASSERT_THAT(m_observer.GetCalls(), Not(IsEmpty()));
        EXPECT_EQ(m_observer.GetCalls().back(), "Capturing nothing");
        for (const std::string& sSerialNumber : serialNumbers)
        {
            EXPECT_EQ(GetShoots(sSerialNumber).back(), "Shoot Continuous") << sSerialNumber;
            EXPECT_TRUE(m_roster.Use(sSerialNumber, [](CCheckedCamera&) {})) << sSerialNumber;
        }
    }

    CConnectedRoster m_connected;
    CCameraRoster& m_roster = m_connected.GetRoster();
    CFakeCameraNoticeObserver m_noticeObserver;
    CCameraNoticeBoard m_notices{m_noticeObserver, m_connected.GetLogger()};
    CFakeSetListObserver m_observer;
    std::vector<std::string> m_storeCalls;
    CFakeCaptureStore m_store{m_storeCalls};
    CFakeSetRecordWriter m_records;
    CSettableClock m_clock;
    CSetCapture m_capture{m_roster, m_notices, m_observer, {.network = m_connected.GetNetwork(), .store = m_store, .records = m_records, .clock = m_clock, .logger = m_connected.GetLogger()}};
};

// --- Spec 6.1: capturing

TEST_F(CSetCaptureTest, shouldRefuseASetAndTellNothingWhenNoCameraIsConnected)
{
    EXPECT_FALSE(m_capture.Request());
    m_capture.Run(START);

    EXPECT_THAT(m_observer.GetCalls(), IsEmpty());
    EXPECT_THAT(m_storeCalls, IsEmpty());
}

TEST_F(CSetCaptureTest, shouldRefuseASecondSetAndTellNothingUntilTheFirstIsOver)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_capture.Request());

    EXPECT_FALSE(m_capture.Request());
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1"));

    m_capture.Run(START);
    EXPECT_TRUE(m_capture.Request());
}

TEST_F(CSetCaptureTest, shouldRefuseASetWithoutWaitingWhileOneIsCaptured)
{
    Connect({"SERIAL1"});
    // Hangs when the request has to wait for the end of the set.
    m_store.SetOnSave([this](const cv::Mat&) { EXPECT_FALSE(m_capture.Request()); });

    CaptureSet();
    EXPECT_THAT(GetSaves(), SizeIs(1));
}

TEST_F(CSetCaptureTest, shouldCaptureARequestedSetOnlyOnce)
{
    Connect({"SERIAL1"});
    CaptureSet();
    m_capture.Run(START);

    EXPECT_THAT(GetSignals(), SizeIs(1));
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldSendOneSignalThroughEachPortInTheOrderOfTheirNumbers)
{
    Connect({"SERIAL6", "SERIAL1", "SERIAL7", "SERIAL2"});
    CaptureSet();

    EXPECT_THAT(GetSignals(), ElementsAre("SendSignals adapter-b adapter-a"));
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL6", "SERIAL7"})
    {
        EXPECT_THAT(GetShoots(sSerialNumber), ElementsAre("Shoot Continuous", "Shoot OnSignal", "Shoot Continuous")) << sSerialNumber;
    }
}

TEST_F(CSetCaptureTest, shouldCaptureACameraThatIsUncheckedAfterTheRequest)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_capture.Request());
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));
    m_capture.Run(START);

    EXPECT_THAT(GetSaves(), ElementsAre(StartsWith("Save /captures/2026-12-29_14-03-26/1MP_1/"), StartsWith("Save /captures/2026-12-29_14-03-26/1MP_2/")));
}

TEST_F(CSetCaptureTest, shouldCaptureWithTheOthersWhenACameraDoesNotWaitForTheSignal)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    RefuseSignals("SERIAL1");
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL1"), IsEmpty());
    EXPECT_THAT(GetCamera("SERIAL1").GetCalls(), Not(Contains("ReadClock")));
    EXPECT_THAT(GetWaits("SERIAL2"), ElementsAre("WaitForImage 5000ms"));
    EXPECT_THAT(GetSaves(), SizeIs(2));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotArrived(1, {"1MP_1"}, 2)));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_image_not_arrived"), HasSubstr("1MP_1: refused by the test"))));
    ASSERT_THAT(m_records.GetAppends(), SizeIs(1));
    EXPECT_EQ(m_records.GetAppends().front().set.shots.front(), (SetShot{.camera = GetCamera("SERIAL1").GetCamera(), .missing = MissingReason::NoImage}));
    // It may have stopped to shoot on its own before it refused.
    ExpectOver({"SERIAL1", "SERIAL2", "SERIAL3"});
}

TEST_F(CSetCaptureTest, shouldSendNoSignalWhenNoCameraWaitsForIt)
{
    Connect({"SERIAL1", "SERIAL2"});
    RefuseSignals("SERIAL1");
    RefuseSignals("SERIAL2");
    CaptureSet();

    EXPECT_THAT(GetSignals(), IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotCaptured()));
    ExpectOver({"SERIAL1", "SERIAL2"});
}

TEST_F(CSetCaptureTest, shouldChangeTheModeOfAllCamerasAtTheSameTime)
{
    static constexpr int CAMERA_COUNT = 4;
    static constexpr seconds LONG_ENOUGH{5};
    Connect({"SERIAL1", "SERIAL2", "SERIAL6", "SERIAL7"});
    std::atomic<int> iStopping = 0;
    std::atomic<int> iResuming = 0;
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL6", "SERIAL7"})
    {
        GetCamera(sSerialNumber).SetOnShoot([&](ShootingMode mode) {
            std::atomic<int>& iCount = mode == ShootingMode::OnSignal ? iStopping : iResuming;
            ++iCount;
            EXPECT_TRUE(WaitUntil([&iCount] { return iCount == CAMERA_COUNT; }, LONG_ENOUGH));
        });
    }

    CaptureSet();
    EXPECT_EQ(iStopping, CAMERA_COUNT);
    EXPECT_EQ(iResuming, CAMERA_COUNT);
}

TEST_F(CSetCaptureTest, shouldWaitForNoOtherImageWhenTheFirstDoesNotArrive)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    GetCamera("SERIAL1").SetSignalAnswer(std::nullopt);
    GetCamera("SERIAL2").SetSignalAnswer(std::nullopt);
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL1"), ElementsAre("WaitForImage 5000ms"));
    EXPECT_THAT(GetWaits("SERIAL2"), ElementsAre("WaitForImage 0ms"));
    EXPECT_THAT(GetWaits("SERIAL3"), ElementsAre("WaitForImage 0ms"));
    // It had arrived long before.
    EXPECT_THAT(GetSaves(), ElementsAre("Save /captures/2026-12-29_14-03-26/5MP_1/SERIAL3-1.bmp"));
}

TEST_F(CSetCaptureTest, shouldWaitForAllImagesTogetherNotLongerThanTheTimeout)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL6"});
    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.arrivalTime = seconds{2}});
    GetCamera("SERIAL2").SetSignalAnswer(SignalAnswer{.arrivalTime = milliseconds{100}});
    GetCamera("SERIAL3").SetSignalAnswer(std::nullopt);
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL1"), ElementsAre("WaitForImage 5000ms"));
    EXPECT_THAT(GetWaits("SERIAL2"), ElementsAre("WaitForImage 3000ms"));
    EXPECT_THAT(GetWaits("SERIAL3"), ElementsAre("WaitForImage 3000ms"));
    EXPECT_THAT(GetWaits("SERIAL6"), ElementsAre("WaitForImage 0ms"));
}

TEST_F(CSetCaptureTest, shouldGoOnWaitingForTheOtherImagesWhenOneArrivesBroken)
{
    Connect({"SERIAL1", "SERIAL2"});
    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.result = std::unexpected{REFUSED}});
    // The time of the first image is read between its signal and its arrival, so that much has passed when it turns out to be broken.
    m_clock.SetReadTime(A_MOMENT);
    CaptureSet();

    ASSERT_THAT(GetWaits("SERIAL2"), SizeIs(1));
    const milliseconds timeout{std::stoi(GetWaits("SERIAL2").front().substr(std::string_view{"WaitForImage "}.size()))};
    EXPECT_GT(timeout, milliseconds{0});
    EXPECT_LE(timeout, CSetCapture::IMAGE_TIMEOUT - A_MOMENT);
    EXPECT_THAT(GetSaves(), ElementsAre("Save /captures/2026-12-29_14-03-26/1MP_2/SERIAL2-1.bmp"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotArrived(1, {"1MP_1"}, 1)));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_image_not_arrived"), HasSubstr("1MP_1: refused by the test"))));
}

TEST_F(CSetCaptureTest, shouldNotWaitAgainForTimeThatPassedBeforeABrokenImage)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.arrivalTime = seconds{2}});
    GetCamera("SERIAL2").SetSignalAnswer(SignalAnswer{.result = std::unexpected{REFUSED}});
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL3"), ElementsAre("WaitForImage 3000ms"));
}

TEST_F(CSetCaptureTest, shouldNeverWaitForANegativeTime)
{
    Connect({"SERIAL1", "SERIAL2"});
    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.arrivalTime = seconds{6}});
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL2"), ElementsAre("WaitForImage 0ms"));
}

TEST_F(CSetCaptureTest, shouldAddTheSetWhenTheCamerasSendImagesAgainAndEndItAfterThat)
{
    Connect({"SERIAL1", "SERIAL6"});
    m_observer.SetOnCall([this](const std::string& sCall) {
        const bool bUsable = m_roster.Use("SERIAL1", [](CCheckedCamera&) {});
        EXPECT_EQ(bUsable, sCall == "Capturing nothing") << sCall;
        if (sCall == "Added 1")
        {
            EXPECT_EQ(GetShoots("SERIAL1").back(), "Shoot Continuous");
            EXPECT_EQ(GetShoots("SERIAL6").back(), "Shoot Continuous");
            EXPECT_THAT(m_records.GetAppends(), SizeIs(1));
        }
    });

    CaptureSet();
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", "Cleared /captures/2026-12-29_14-03-26", "Added 1", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldTellThatASetIsOverBeforeTheNumberOfTheNext)
{
    Connect({"SERIAL1"});
    std::future<bool> next;
    m_observer.SetOnCall([&](const std::string& sCall) {
        if (sCall == "Capturing nothing")
        {
            next = std::async(std::launch::async, [this] { return m_capture.Request(); });
            EXPECT_EQ(next.wait_for(A_MOMENT), std::future_status::timeout);
        }
    });

    CaptureSet();
    ASSERT_TRUE(next.valid());
    EXPECT_TRUE(next.get());
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing", "Capturing 2"));
}

TEST_F(CSetCaptureTest, shouldTellTheNumberOfASetBeforeAnythingElseOfIt)
{
    Connect({"SERIAL1"});
    std::future<void> captured;
    m_observer.SetOnCall([&](const std::string& sCall) {
        if (sCall == "Capturing 1")
        {
            captured = std::async(std::launch::async, [this] { m_capture.Run(START); });
            EXPECT_EQ(captured.wait_for(A_MOMENT), std::future_status::timeout);
        }
    });

    EXPECT_TRUE(m_capture.Request());
    ASSERT_TRUE(captured.valid());
    captured.get();
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldExpectImagesFromTheEndOfTheCaptureOn)
{
    Connect({"SERIAL1", "SERIAL6"});
    m_store.SetOnSave([](const cv::Mat&) { std::this_thread::sleep_for(A_MOMENT); });
    const steady_clock::time_point before = steady_clock::now();
    CaptureSet();
    const steady_clock::duration took = steady_clock::now() - before;

    EXPECT_TRUE(m_roster.UseEachConnected([took](CCheckedCamera&, int, steady_clock::time_point connectedAt) {
        EXPECT_GE(connectedAt, START + 2 * A_MOMENT);
        EXPECT_LE(connectedAt, START + took);
    }));
}

TEST_F(CSetCaptureTest, shouldEndWithoutASetWhenThePortsSendNoSignal)
{
    Connect({"SERIAL1", "SERIAL6"});
    m_connected.GetNetwork().SetSignalResult(FIRST_PORT_ID, std::unexpected{REFUSED});
    m_connected.GetNetwork().SetSignalResult(SECOND_PORT_ID, std::unexpected{REFUSED});
    CaptureSet();

    EXPECT_THAT(GetWaits("SERIAL1"), IsEmpty());
    EXPECT_THAT(GetSetLines(), IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotCaptured()));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_not_captured"), HasSubstr("refused by the test"))));
    ExpectOver({"SERIAL1", "SERIAL6"});
}

TEST_F(CSetCaptureTest, shouldMakeASetOfTheImagesThatArrivedWhenOnlyOnePortSendsASignal)
{
    Connect({"SERIAL1", "SERIAL6"});
    m_connected.GetNetwork().SetSignalResult(FIRST_PORT_ID, std::unexpected{REFUSED});
    CaptureSet();

    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));
    EXPECT_THAT(GetSaves(), ElementsAre("Save /captures/2026-12-29_14-03-26/12MP_1/SERIAL6-1.bmp"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotArrived(1, {"1MP_1"}, 1)));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_image_not_arrived"), HasSubstr("refused by the test"))));
}

// --- Spec 6.2: saving

TEST_F(CSetCaptureTest, shouldSaveTheFirstSetInANewFolderWithOneForEachCheckedCamera)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL8"});
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_TRUE(m_roster.Lend("SERIAL3", START, {}).has_value());
    CaptureSet();

    EXPECT_THAT(m_storeCalls, ElementsAre("GetAvailableBytes",
                                          "CreateSetFolder 2026-12-29_14-03-26 1MP_1, 1MP_2, 5MP_1, MODEL-1M (SERIAL8)",
                                          "Save /captures/2026-12-29_14-03-26/1MP_1/SERIAL1-1.bmp",
                                          "Save /captures/2026-12-29_14-03-26/MODEL-1M (SERIAL8)/SERIAL8-1.bmp"));
}

TEST_F(CSetCaptureTest, shouldNameTheFolderAfterTheTimeAtWhichItIsCreated)
{
    Connect({"SERIAL1"});
    LocalTime atRun = NOW;
    atRun.iSecond = 20;
    m_clock.Set({});
    ASSERT_TRUE(m_capture.Request());
    m_clock.Set(atRun);
    GetCamera("SERIAL1").SetOnShoot([this](ShootingMode mode) { m_clock.Set(mode == ShootingMode::OnSignal ? NOW : LocalTime{}); });
    m_capture.Run(START);

    EXPECT_THAT(m_storeCalls, Contains("CreateSetFolder 2026-12-29_14-03-20 1MP_1"));
    ASSERT_THAT(m_observer.GetSets(), SizeIs(1));
    EXPECT_EQ(m_observer.GetSets().front().requestedAt, NOW);
}

TEST_F(CSetCaptureTest, shouldGoOnInTheSameFolderWhenACameraIsLostOrInspected)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    CaptureSet();
    m_roster.MarkLost("SERIAL2", START);
    CaptureSet();
    ASSERT_TRUE(m_roster.Lend("SERIAL3", START, {}).has_value());
    CaptureSet();

    EXPECT_THAT(Filter(m_storeCalls, "CreateSetFolder"), SizeIs(1));
    EXPECT_THAT(GetSaves(), Contains("Save /captures/2026-12-29_14-03-26/1MP_1/SERIAL1-3.bmp"));
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing", "Capturing 2", "Added 2", "Capturing nothing", "Capturing 3", "Added 3", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldStartANewFolderAndListWhenTheCheckedCamerasHaveChanged)
{
    Connect({"SERIAL1", "SERIAL2"});
    CaptureSet();
    CaptureSet();
    Connect({"SERIAL3"});
    CaptureSet();
    EXPECT_THAT(m_observer.GetSets(), ElementsAre(FieldsAre(1, _, SizeIs(3))));
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));
    CaptureSet();

    EXPECT_THAT(Filter(m_observer.GetCalls(), "C"), ElementsAre("Capturing 1", "Cleared /captures/2026-12-29_14-03-26", "Capturing nothing",
                                                                "Capturing 2", "Capturing nothing",
                                                                "Capturing 1", "Cleared /captures/2026-12-29_14-03-26-2", "Capturing nothing",
                                                                "Capturing 1", "Cleared /captures/2026-12-29_14-03-26-3", "Capturing nothing"));
    EXPECT_EQ(m_storeCalls.back(), "Save /captures/2026-12-29_14-03-26-3/5MP_1/SERIAL3-1.bmp");
}

TEST_F(CSetCaptureTest, shouldLeaveTheCamerasAloneWhenTheDiskHasTooLittleSpace)
{
    Connect({"SERIAL1"});
    const std::vector<std::string> callsBefore = m_connected.GetNetwork().GetCalls();
    m_store.SetAvailableBytes(CSetCapture::MINIMUM_FREE_BYTES - 1);
    CaptureSet();

    EXPECT_EQ(m_connected.GetNetwork().GetCalls(), callsBefore);
    EXPECT_THAT(m_storeCalls, ElementsAre("GetAvailableBytes"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(Optional(VariantWith<DiskSpaceLow>(FieldsAre(CSetCapture::MINIMUM_FREE_BYTES - 1)))));
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldLookAtTheSpaceOnTheDiskForEverySet)
{
    Connect({"SERIAL1"});
    m_store.SetAvailableBytes(CSetCapture::MINIMUM_FREE_BYTES);
    CaptureSet();
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));

    m_store.SetAvailableBytes(CSetCapture::MINIMUM_FREE_BYTES - 1);
    CaptureSet();
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));
    EXPECT_THAT(m_noticeObserver.GetCalls(), SizeIs(1));
}

TEST_F(CSetCaptureTest, shouldFreeEachImageAsSoonAsItIsSaved)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    std::vector<cv::Mat> saved;
    m_store.SetOnSave([&saved](const cv::Mat& image) {
        for (const cv::Mat& earlier : saved)
        {
            EXPECT_EQ(earlier.u->refcount, 1) << "somebody else still has an image that was saved";
        }
        saved.push_back(image);
    });

    CaptureSet();
    EXPECT_THAT(saved, SizeIs(3));
}

// --- Spec 6.3: cameras without an image

TEST_F(CSetCaptureTest, shouldNotTellAPersonAboutACameraThatWasLostOrInspectedBefore)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_TRUE(m_roster.Lend("SERIAL3", START, {}).has_value());
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    ASSERT_THAT(m_observer.GetSets(), SizeIs(1));
    EXPECT_THAT(m_observer.GetSets().front().shots, ElementsAre(_,
                                                                SetShot{.camera = GetCamera("SERIAL2").GetCamera(), .missing = MissingReason::NotConnected},
                                                                SetShot{.camera = GetCamera("SERIAL3").GetCamera(), .missing = MissingReason::Inspecting}));
}

TEST_F(CSetCaptureTest, shouldSaveTheOtherImagesAndTellAPersonWhenSomeDoNotArrive)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL8"});
    GetCamera("SERIAL1").SetSignalAnswer(std::nullopt);
    GetCamera("SERIAL8").SetSignalAnswer(std::nullopt);
    CaptureSet();

    EXPECT_THAT(GetSaves(), ElementsAre("Save /captures/2026-12-29_14-03-26/1MP_2/SERIAL2-1.bmp"));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotArrived(1, {"1MP_1", "MODEL-1M (SERIAL8)"}, 1)));
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));
}

TEST_F(CSetCaptureTest, shouldSaveTheOtherImagesAndTellAPersonOnceWhenSomeCannotBeSaved)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    RefuseSaves({1, 3});
    CaptureSet();

    EXPECT_THAT(GetSaves(), SizeIs(3));
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotSaved(1, "/full/1")));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_not_saved"), HasSubstr("no space for image 1"), HasSubstr("no space for image 3"))));
    ASSERT_THAT(m_observer.GetSets(), SizeIs(1));
    EXPECT_EQ(sets::CountSaved(m_observer.GetSets().front()), 1);
}

TEST_F(CSetCaptureTest, shouldShowTheProblemOfTheDiskLastWhenAnImageDidNotArriveEither)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    GetCamera("SERIAL2").SetSignalAnswer(std::nullopt);
    RefuseSaves({1});
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotArrived(1, {"1MP_2"}, 1), IsNotSaved(1, "/full/1")));
}

TEST_F(CSetCaptureTest, shouldMakeNoSetAndUseItsNumberAgainWhenNoImageArrives)
{
    Connect({"SERIAL1", "SERIAL2"});
    CaptureSet();
    GetCamera("SERIAL1").SetSignalAnswer(std::nullopt);
    GetCamera("SERIAL2").SetSignalAnswer(std::nullopt);
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotCaptured()));
    EXPECT_THAT(m_records.GetAppends(), SizeIs(1));
    ExpectOver({"SERIAL1", "SERIAL2"});

    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{});
    CaptureSet();
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing", "Capturing 2", "Capturing nothing", "Capturing 2", "Added 2", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldMakeNoSetAndUseItsNumberAgainWhenNoImageCanBeSaved)
{
    Connect({"SERIAL1", "SERIAL2"});
    RefuseSaves({1, 2});
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotSaved(1, "/full/1")));
    EXPECT_THAT(m_records.GetAppends(), IsEmpty());
    EXPECT_THAT(Filter(GetSetLines(), "[info] set_saved"), IsEmpty());
    ExpectOver({"SERIAL1", "SERIAL2"});

    CaptureSet();
    // The folder is there already.
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Capturing nothing", "Capturing 1", "Added 1", "Capturing nothing"));
}

TEST_F(CSetCaptureTest, shouldKeepTheListAndTryAgainWhenTheNewFolderCannotBeCreated)
{
    Connect({"SERIAL1"});
    CaptureSet();
    Connect({"SERIAL2"});
    const std::vector<std::string> callsBefore = m_connected.GetNetwork().GetCalls();
    m_store.SetCreateFolderResult(std::unexpected{StorageFailure{.folder = "/captures", .sCause = "read-only"}});
    CaptureSet();

    EXPECT_EQ(m_connected.GetNetwork().GetCalls(), callsBefore);
    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotSaved(1, "/captures")));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_not_saved"), HasSubstr("read-only"))));
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));

    m_store.SetCreateFolderResult({});
    CaptureSet();
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing", "Capturing 1", "Capturing nothing", "Capturing 1", "Cleared /captures/2026-12-29_14-03-26-2", "Added 1", "Capturing nothing"));
}

// --- Spec 6.4 and 6.5: the list and the record

TEST_F(CSetCaptureTest, shouldTellWhatTheSetHasOfEachCamera)
{
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL3", "SERIAL7"})
    {
        GetCamera(sSerialNumber).SetValue(CameraSetting::Exposure, {.value = 13.936, .minimum = 0.01, .maximum = 1000.0});
        GetCamera(sSerialNumber).SetValue(CameraSetting::Gain, {.value = 6.1, .minimum = 0.0, .maximum = 20.8});
    }
    GetCamera("SERIAL1").SetClock("clock of a camera without an image");
    GetCamera("SERIAL2").SetClock("clock of port 1");
    GetCamera("SERIAL6").SetClock("clock of port 2");
    GetCamera("SERIAL7").SetClock("clock of port 2");
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL7"});
    m_roster.MarkLost("SERIAL4", START);
    ASSERT_TRUE(m_roster.Lend("SERIAL5", START, {}).has_value());
    GetCamera("SERIAL1").SetSignalAnswer(std::nullopt);
    GetCamera("SERIAL7").SetSignalAnswer(SignalAnswer{.lateness = std::chrono::microseconds{340}});
    RefuseSaves({3});
    CaptureSet();

    const SyncSet expected{.number = 1,
                           .requestedAt = NOW,
                           .shots = {{.camera = GetCamera("SERIAL1").GetCamera(), .missing = MissingReason::NoImage},
                                     {.camera = GetCamera("SERIAL2").GetCamera(), .image = FOLDER / "1MP_2" / "SERIAL2-1.bmp", .clockNumber = 1, .cameraTimeNs = FIRST_PORT_START_NS + 10'000 * NS_PER_US, .exposureMs = 10.0, .gainDb = 0.0},
                                     {.camera = GetCamera("SERIAL3").GetCamera(), .image = FOLDER / "5MP_1" / "SERIAL3-1.bmp", .exposureMs = 13.936, .gainDb = 6.1},
                                     {.camera = GetCamera("SERIAL4").GetCamera(), .missing = MissingReason::NotConnected},
                                     {.camera = GetCamera("SERIAL5").GetCamera(), .missing = MissingReason::Inspecting},
                                     {.camera = GetCamera("SERIAL6").GetCamera(), .missing = MissingReason::NotSaved, .clockNumber = 2, .cameraTimeNs = SECOND_PORT_START_NS + 10'000 * NS_PER_US, .exposureMs = 10.0, .gainDb = 0.0},
                                     {.camera = GetCamera("SERIAL7").GetCamera(), .image = FOLDER / "12MP_2" / "SERIAL7-1.bmp", .clockNumber = 2, .cameraTimeNs = SECOND_PORT_START_NS + (13'936 + 340) * NS_PER_US, .exposureMs = 13.936, .gainDb = 6.1}}};
    EXPECT_THAT(m_records.GetAppends(), ElementsAre(FieldsAre(FOLDER, expected)));
    EXPECT_THAT(m_observer.GetSets(), ElementsAre(expected));
}

TEST_F(CSetCaptureTest, shouldReadTheClocksOnceForEachSetWhenTheCamerasWaitForTheSignal)
{
    Connect({"SERIAL1"});
    CaptureSet();
    const std::vector<std::string> calls = GetCamera("SERIAL1").GetCalls();
    const auto stopped = std::ranges::find(calls, "Shoot OnSignal");

    EXPECT_EQ(std::ranges::count(calls, "ReadClock"), 1);
    EXPECT_NE(std::ranges::find(stopped, calls.end(), "ReadClock"), calls.end());
}

TEST_F(CSetCaptureTest, shouldKeepTheSetAndTellAPersonWhenItCannotBeRecorded)
{
    Connect({"SERIAL1"});
    m_records.SetAppendResult(std::unexpected{StorageFailure{.folder = FOLDER, .sCause = "the record is read-only"}});
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotSaved(1, FOLDER)));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_not_saved"), HasSubstr("the record is read-only"))));
    EXPECT_THAT(m_observer.GetSets(), ElementsAre(FieldsAre(1, NOW, SizeIs(1))));
    EXPECT_THAT(GetSetLines(), Contains(StartsWith("[info] set_saved set=1 saved_count=1")));

    CaptureSet();
    EXPECT_THAT(m_observer.GetSets(), SizeIs(2));
}

TEST_F(CSetCaptureTest, shouldTellAPersonOnceWhenNeitherAnImageNorTheRecordCanBeSaved)
{
    Connect({"SERIAL1", "SERIAL2"});
    RefuseSaves({2});
    m_records.SetAppendResult(std::unexpected{StorageFailure{.folder = FOLDER, .sCause = "the record is read-only"}});
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), ElementsAre(IsNotSaved(1, "/full/2")));
    EXPECT_THAT(m_connected.GetLogger().GetLines(), Contains(AllOf(StartsWith("[error] set_not_saved"), HasSubstr("no space for image 2"), HasSubstr("the record is read-only"))));
}

// --- Spec 8.4: the log

TEST_F(CSetCaptureTest, shouldLogTheSignalEachImageThatArrivedAndTheSavedSet)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL6"});
    GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.arrivalTime = milliseconds{35}});
    GetCamera("SERIAL2").SetSignalAnswer(std::nullopt);
    GetCamera("SERIAL6").SetSignalAnswer(SignalAnswer{.arrivalTime = milliseconds{282}});
    RefuseSaves({2});
    CaptureSet();

    EXPECT_THAT(GetSetLines(), ElementsAre("[info] set_requested set=1",
                                           "[info] set_image_received set=1 camera=1MP_1 received_at=2026-12-29T14:03:26.447+09:00",
                                           "[info] set_image_received set=1 camera=5MP_1 received_at=2026-12-29T14:03:26.512+09:00",
                                           "[info] set_image_received set=1 camera=12MP_1 received_at=2026-12-29T14:03:26.694+09:00",
                                           "[info] set_saved set=1 saved_count=2 folder=/captures/2026-12-29_14-03-26"));
}

TEST_F(CSetCaptureTest, shouldLogWhenAnImageArrivedAlsoInAnotherSecondOrYear)
{
    struct Arrival
    {
        LocalTime requestedAt;
        milliseconds arrivalTime;
        std::string sReceivedAt;
    };
    const std::vector<Arrival> arrivals{
        {.requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 900}, .arrivalTime = milliseconds{2150}, .sReceivedAt = "2026-12-29T14:03:29.050+09:00"},
        {.requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 59, .iUtcOffsetMinutes = 540, .iMillisecond = 999}, .arrivalTime = milliseconds{1}, .sReceivedAt = "2026-12-29T14:04:00.000+09:00"},
        {.requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = 540, .iMillisecond = 950}, .arrivalTime = milliseconds{100}, .sReceivedAt = "2026-12-29T15:00:00.050+09:00"},
        {.requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = -210, .iMillisecond = 950}, .arrivalTime = milliseconds{100}, .sReceivedAt = "2026-12-30T00:00:00.050-03:30"},
        {.requestedAt = {.iYear = 2027, .iMonth = 2, .iDay = 28, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = 540, .iMillisecond = 950}, .arrivalTime = milliseconds{100}, .sReceivedAt = "2027-03-01T00:00:00.050+09:00"},
        {.requestedAt = {.iYear = 2028, .iMonth = 2, .iDay = 28, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = 540, .iMillisecond = 950}, .arrivalTime = milliseconds{100}, .sReceivedAt = "2028-02-29T00:00:00.050+09:00"},
        {.requestedAt = {.iYear = 2026, .iMonth = 12, .iDay = 31, .iHour = 23, .iMinute = 59, .iSecond = 59, .iUtcOffsetMinutes = 540, .iMillisecond = 950}, .arrivalTime = milliseconds{100}, .sReceivedAt = "2027-01-01T00:00:00.050+09:00"},
    };
    Connect({"SERIAL1"});

    for (const Arrival& arrival : arrivals)
    {
        m_clock.Set(arrival.requestedAt);
        GetCamera("SERIAL1").SetSignalAnswer(SignalAnswer{.arrivalTime = arrival.arrivalTime});
        CaptureSet();
        EXPECT_THAT(Filter(GetSetLines(), "[info] set_image_received").back(), HasSubstr("received_at=" + arrival.sReceivedAt));
    }
}

// --- Spec 8.2, 9.3: errors that nobody expects, and the end of the program

TEST_F(CSetCaptureTest, shouldWaitForTheOtherCamerasWhenOneFailsUnexpectedly)
{
    Connect({"SERIAL1", "SERIAL2"});
    ThrowOnShoot("SERIAL1", ShootingMode::OnSignal, "unexpected");
    std::atomic<bool> bStopped = false;
    GetCamera("SERIAL2").SetOnShoot([&bStopped](ShootingMode mode) {
        if (mode == ShootingMode::OnSignal)
        {
            std::this_thread::sleep_for(A_MOMENT);
            bStopped = true;
        }
        else
        {
            EXPECT_TRUE(bStopped);
        }
    });
    ASSERT_TRUE(m_capture.Request());

    EXPECT_THROW(m_capture.Run(START), std::runtime_error);
    EXPECT_THAT(GetSignals(), IsEmpty());
    ExpectOver({"SERIAL1", "SERIAL2"});
}

TEST_F(CSetCaptureTest, shouldEndTheSetWhenSavingFailsUnexpectedly)
{
    Connect({"SERIAL1", "SERIAL2"});
    m_store.SetOnSave([iSave = 0](const cv::Mat&) mutable {
        if (++iSave == 2)
        {
            throw std::runtime_error{"unexpected"};
        }
    });
    ASSERT_TRUE(m_capture.Request());

    EXPECT_THROW(m_capture.Run(START), std::runtime_error);
    EXPECT_THAT(m_observer.GetSets(), IsEmpty());
    ExpectOver({"SERIAL1", "SERIAL2"});

    // The first image was saved, and the next set must not take its place.
    CaptureSet();
    EXPECT_THAT(m_observer.GetSets(), ElementsAre(FieldsAre(2, _, _)));
}

TEST_F(CSetCaptureTest, shouldLetTheFirstErrorOutWhenTheCamerasFailToResumeAsWell)
{
    Connect({"SERIAL1", "SERIAL2"});
    m_store.SetOnSave([](const cv::Mat&) { throw std::runtime_error{"while saving"}; });
    ThrowOnShoot("SERIAL1", ShootingMode::Continuous, "while resuming");
    ASSERT_TRUE(m_capture.Request());

    EXPECT_THAT([this] { m_capture.Run(START); }, testing::ThrowsMessage<std::runtime_error>("while saving"));
    ExpectOver({"SERIAL1", "SERIAL2"});
    // Whoever gets the first one logs it.
    EXPECT_THAT(Filter(m_connected.GetLogger().GetLines(), "[error]"), ElementsAre("[error] unexpected_error cause=\"while resuming\""));
}

TEST_F(CSetCaptureTest, shouldLogEveryErrorThatItDoesNotLetOutWhenSeveralCamerasFailToResume)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL3"})
    {
        ThrowOnShoot(sSerialNumber, ShootingMode::Continuous, "error of " + sSerialNumber);
    }
    ASSERT_TRUE(m_capture.Request());

    EXPECT_THAT([this] { m_capture.Run(START); }, testing::ThrowsMessage<std::runtime_error>("error of SERIAL1"));
    EXPECT_THAT(Filter(m_connected.GetLogger().GetLines(), "[error]"), ElementsAre("[error] unexpected_error cause=\"error of SERIAL2\"", "[error] unexpected_error cause=\"error of SERIAL3\""));
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));
}

TEST_F(CSetCaptureTest, shouldAddASavedSetAlsoWhenTheCamerasFailToResume)
{
    Connect({"SERIAL1", "SERIAL2"});
    ThrowOnShoot("SERIAL1", ShootingMode::Continuous, "while resuming");
    ASSERT_TRUE(m_capture.Request());

    EXPECT_THAT([this] { m_capture.Run(START); }, testing::ThrowsMessage<std::runtime_error>("while resuming"));
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", _, "Added 1", "Capturing nothing"));
    ExpectOver({"SERIAL1", "SERIAL2"});
}

TEST_F(CSetCaptureTest, shouldNotTellAPersonWhenACameraRefusesToResume)
{
    Connect({"SERIAL1"});
    CFakeLiveCamera& camera = GetCamera("SERIAL1");
    camera.SetOnShoot([&camera](ShootingMode mode) {
        camera.SetTaskResult(CameraTask::Shoot, mode == ShootingMode::Continuous ? std::expected<void, CameraError>{std::unexpect, REFUSED} : std::expected<void, CameraError>{});
    });
    CaptureSet();

    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(m_observer.GetSets(), SizeIs(1));
}

TEST_F(CSetCaptureTest, shouldCreateNoFolderWhenTheProgramHasGivenTheCamerasAway)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_capture.Request());
    const std::vector<std::unique_ptr<CCheckedCamera>> cameras = m_roster.TakeAll();
    m_capture.Run(START);

    EXPECT_THAT(m_storeCalls, IsEmpty());
    EXPECT_THAT(m_noticeObserver.GetCalls(), IsEmpty());
    EXPECT_THAT(GetShoots("SERIAL1"), ElementsAre("Shoot Continuous"));
    EXPECT_THAT(m_observer.GetCalls(), ElementsAre("Capturing 1", "Capturing nothing"));
}
