#include "FakeCameraNetwork.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <latch>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"
#include "FakeLiveCamera.h"
#include "ILiveCamera.h"
#include "NameOrder.h"
#include "NetworkSurvey.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::ElementsAre;
using testing::IsEmpty;
using testing::SizeIs;

static constexpr seconds TIMEOUT{30};
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused by the test"};

/** @brief A function of a connected camera that a test can make fail. */
struct TaskCall
{
    CameraTask task;                                     ///< What it is
    std::function<std::optional<CameraErrorKind>()> run; ///< Calls it and tells how it ended, or nothing when it worked
};

/** @brief Tell how something ended, or nothing when it worked. */
template <typename Value>
static std::optional<CameraErrorKind> GetErrorKind(const std::expected<Value, CameraError>& result)
{
    return result ? std::nullopt : std::optional{result.error().kind};
}

/** @brief Get the serial numbers of cameras in the order of the names that a person sees. */
static std::vector<std::string> SortByName(std::vector<FoundCamera> cameras)
{
    std::ranges::sort(cameras, [](const FoundCamera& left, const FoundCamera& right) { return names::Less(GetCameraName(left.camera), GetCameraName(right.camera)); });

    std::vector<std::string> serialNumbers;
    for (const FoundCamera& found : cameras)
    {
        serialNumbers.push_back(found.camera.sSerialNumber);
    }

    return serialNumbers;
}

/** @brief Nine cameras, of which the tests connect to a color camera and a grey one. */
class CFakeCameraNetworkTest : public testing::Test
{
protected:
    /** @brief Connect to a camera, which has to work. */
    [[nodiscard]] std::unique_ptr<ILiveCamera> Connect(const CFakeLiveCamera& camera)
    {
        std::expected<std::unique_ptr<ILiveCamera>, CameraError> result = Open(camera);
        if (!result)
        {
            throw std::runtime_error{result.error().sCause};
        }

        return std::move(*result);
    }

    /** @brief Try to connect to a camera. */
    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CFakeLiveCamera& camera, milliseconds timeout = TIMEOUT, const std::stop_token& stopToken = {})
    {
        return m_network.Open(camera.GetCamera(), timeout, stopToken);
    }

    CFakeCameraNetwork m_network;
    CFakeLiveCamera& m_grey = m_network.GetCamera("SERIAL1");
    CFakeLiveCamera& m_color = m_network.GetCamera("SERIAL3");
};

TEST_F(CFakeCameraNetworkTest, shouldFindNineCamerasOnTwoPorts)
{
    const std::expected<NetworkSurvey, CameraError> survey = m_network.Find(TIMEOUT, {});

    ASSERT_TRUE(survey.has_value());
    EXPECT_THAT(survey->cameras, SizeIs(9));
    EXPECT_THAT(survey->ports, SizeIs(2));
    std::set<std::string> usedPortIds;
    for (const FoundCamera& found : survey->cameras)
    {
        EXPECT_FALSE(found.bInUse);
        usedPortIds.insert(found.sPortId);
    }
    EXPECT_THAT(usedPortIds, testing::UnorderedElementsAre(survey->ports[0].sId, survey->ports[1].sId));
}

TEST_F(CFakeCameraNetworkTest, shouldFindTheCamerasInAnotherOrderThanThatOfTheirNames)
{
    const std::vector<FoundCamera> cameras = CFakeCameraNetwork::GetSurvey().cameras;

    EXPECT_THAT(SortByName(cameras), ElementsAre("SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL7", "SERIAL8", "SERIAL9"));
    EXPECT_NE(cameras.front().camera.sSerialNumber, "SERIAL1");
}

TEST_F(CFakeCameraNetworkTest, shouldFindWhatTheTestSets)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    survey.cameras.resize(1);
    survey.ports.front().linkBitsPerSecond = std::nullopt;
    m_network.SetFindResult(survey);

    const std::expected<NetworkSurvey, CameraError> found = m_network.Find(TIMEOUT, {});

    ASSERT_TRUE(found.has_value());
    EXPECT_THAT(found->cameras, SizeIs(1));
    EXPECT_FALSE(found->ports.front().linkBitsPerSecond.has_value());
}

TEST_F(CFakeCameraNetworkTest, shouldFailToFindWhenTheTestWantsIt)
{
    m_network.SetFindResult(std::unexpected{REFUSED});

    const std::expected<NetworkSurvey, CameraError> found = m_network.Find(TIMEOUT, {});

    ASSERT_FALSE(found.has_value());
    EXPECT_EQ(found.error().kind, CameraErrorKind::Failed);
    EXPECT_EQ(found.error().sCause, REFUSED.sCause);
}

TEST_F(CFakeCameraNetworkTest, shouldTimeOutWhenASearchTakesLongerThanItsLimit)
{
    m_network.SetFindTime(TIMEOUT + milliseconds{1});

    EXPECT_EQ(GetErrorKind(m_network.Find(TIMEOUT, {})), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(m_network.Find(TIMEOUT + milliseconds{1}, {})), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldNotConnectToACameraThatAnotherProgramUses)
{
    m_grey.SetInUse(true);

    const std::expected<NetworkSurvey, CameraError> survey = m_network.Find(TIMEOUT, {});

    ASSERT_TRUE(survey.has_value());
    for (const FoundCamera& found : survey->cameras)
    {
        EXPECT_EQ(found.bInUse, found.camera == m_grey.GetCamera());
    }
    EXPECT_EQ(GetErrorKind(Open(m_grey)), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(Open(m_color)), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldRunTheCodeOfTheTestInEverySearch)
{
    std::stop_source stopSource;
    m_network.SetOnFind([&stopSource](const std::stop_token&) { stopSource.request_stop(); });
    EXPECT_EQ(GetErrorKind(m_network.Find(TIMEOUT, stopSource.get_token())), CameraErrorKind::Stopped);

    m_network.SetOnFind([](const std::stop_token&) { throw std::runtime_error{"broken"}; });
    EXPECT_THROW((void)m_network.Find(TIMEOUT, {}), std::runtime_error);
}

TEST_F(CFakeCameraNetworkTest, shouldLetASearchWaitForTheTest)
{
    std::latch searching{1};
    std::latch released{1};
    m_network.SetOnFind([&searching, &released](const std::stop_token&) {
        searching.count_down();
        released.wait();
    });
    std::expected<NetworkSurvey, CameraError> found;
    std::jthread searcher{[this, &found] { found = m_network.Find(TIMEOUT, {}); }};

    searching.wait();
    // The cameras can be used meanwhile.
    EXPECT_EQ(GetErrorKind(Open(m_grey)), std::nullopt);
    released.count_down();
    searcher.join();

    EXPECT_THAT(found->cameras, SizeIs(9));
}

TEST_F(CFakeCameraNetworkTest, shouldWriteDownEveryCallInItsOrder)
{
    (void)m_network.Find(TIMEOUT, {});
    {
        const std::unique_ptr<ILiveCamera> pColor = Connect(m_color);
        (void)pColor->Write(CameraSetting::Exposure, 12.5);
        const std::unique_ptr<ILiveCamera> pGrey = Connect(m_grey);
        (void)pGrey->Shoot(ShootingMode::Continuous, {});
        (void)pColor->Read(CameraSetting::BalanceRed);
        (void)pColor->Shoot(ShootingMode::OnRequest, {});
        (void)pColor->RequestImage();
        (void)pColor->WaitForImage(seconds{5});
    }

    EXPECT_THAT(m_network.GetCalls(),
                ElementsAre("Find 30000ms",
                            "SERIAL3 Open 30000ms",
                            "SERIAL3 Write Exposure 12.5",
                            "SERIAL1 Open 30000ms",
                            "SERIAL1 Shoot Continuous",
                            "SERIAL3 Read BalanceRed",
                            "SERIAL3 Shoot OnRequest",
                            "SERIAL3 RequestImage",
                            "SERIAL3 WaitForImage 5000ms",
                            "SERIAL1 Disconnect",
                            "SERIAL3 Disconnect"));
    EXPECT_THAT(m_grey.GetCalls(), ElementsAre("Open 30000ms", "Shoot Continuous", "Disconnect"));
}

TEST_F(CFakeCameraNetworkTest, shouldWriteDownTheCallsForTheOtherValues)
{
    {
        const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);
        (void)pCamera->StartWhiteBalance();
        (void)pCamera->IsWhiteBalanceRunning();
        (void)pCamera->StopWhiteBalance();
        (void)pCamera->ReadShooting();
        (void)pCamera->RestoreShooting({.sMode = "Off", .sSignalSource = "Software"}, false);
        (void)pCamera->RestoreShooting({.sMode = "Off", .sSignalSource = "Software"}, true);
        (void)pCamera->ReadClockSync();
        (void)pCamera->WriteClockSync(true);
        (void)pCamera->WriteClockSync(false);
        (void)pCamera->ReadClock();
        (void)pCamera->ReadLostFrameCount();
    }

    EXPECT_THAT(m_color.GetCalls(),
                ElementsAre("Open 30000ms", "StartWhiteBalance", "IsWhiteBalanceRunning", "StopWhiteBalance",
                            "ReadShooting", "RestoreShooting Off Software", "RestoreShooting Off Software with keys", "ReadClockSync", "WriteClockSync true", "WriteClockSync false", "ReadClock", "ReadLostFrameCount", "Disconnect"));
}

TEST_F(CFakeCameraNetworkTest, shouldKeepTheValuesOfACameraAfterItIsDisconnected)
{
    std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_TRUE(m_grey.IsConnected());
    EXPECT_TRUE(pCamera->Write(CameraSetting::Gain, 6.0).has_value());

    pCamera.reset();

    EXPECT_FALSE(m_grey.IsConnected());
    pCamera = Connect(m_grey);
    EXPECT_EQ(pCamera->Read(CameraSetting::Gain)->value, 6.0);
}

TEST_F(CFakeCameraNetworkTest, shouldConnectOnlyOnceAtATime)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_EQ(GetErrorKind(Open(m_grey)), CameraErrorKind::Failed);
    EXPECT_TRUE(m_grey.IsConnected());
}

TEST_F(CFakeCameraNetworkTest, shouldNotConnectToACameraThatDoesNotExist)
{
    EXPECT_EQ(GetErrorKind(m_network.Open({.sSerialNumber = "SERIAL10", .sModelName = "", .sTableName = ""}, TIMEOUT, {})), CameraErrorKind::Failed);
}

TEST_F(CFakeCameraNetworkTest, shouldFailToConnectUntilTheTestAllowsIt)
{
    m_grey.SetOpenResult(std::unexpected{REFUSED});
    EXPECT_EQ(GetErrorKind(Open(m_grey)), CameraErrorKind::Failed);
    EXPECT_FALSE(m_grey.IsConnected());

    m_grey.SetOpenResult({});
    EXPECT_EQ(GetErrorKind(Open(m_grey)), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldTimeOutWhenConnectingTakesLongerThanItsLimit)
{
    m_grey.SetOpenTime(seconds{8});

    EXPECT_EQ(GetErrorKind(Open(m_grey, seconds{5})), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(Open(m_grey, seconds{30})), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldRunTheCodeOfTheTestInEveryConnection)
{
    std::stop_source stopSource;
    m_grey.SetOnOpen([&stopSource](const std::stop_token&) { stopSource.request_stop(); });
    EXPECT_EQ(GetErrorKind(Open(m_grey, TIMEOUT, stopSource.get_token())), CameraErrorKind::Stopped);

    m_grey.SetOnOpen([](const std::stop_token&) { throw std::runtime_error{"broken"}; });
    EXPECT_THROW((void)Open(m_grey), std::runtime_error);

    m_grey.SetOnOpen({});
    std::optional<bool> bConnected;
    m_grey.SetOnOpened([this, &bConnected] { bConnected = m_grey.IsConnected(); });
    EXPECT_EQ(GetErrorKind(Open(m_grey)), std::nullopt);
    EXPECT_EQ(bConnected, true);
}

TEST_F(CFakeCameraNetworkTest, shouldLetTheOthersGoOnWhileOneCameraIsConnecting)
{
    std::latch connecting{1};
    m_grey.SetOnOpen([&connecting](const std::stop_token& stopToken) {
        connecting.count_down();
        std::latch stopped{1};
        const std::stop_callback onStop{stopToken, [&stopped] { stopped.count_down(); }};
        stopped.wait();
    });
    std::optional<CameraErrorKind> ended;
    std::jthread connector{[this, &ended](const std::stop_token& stopToken) { ended = GetErrorKind(Open(m_grey, TIMEOUT, stopToken)); }};

    connecting.wait();
    EXPECT_TRUE(Connect(m_color)->Write(CameraSetting::Exposure, 5.0).has_value());
    connector.request_stop();
    connector.join();

    EXPECT_EQ(ended, CameraErrorKind::Stopped);
}

TEST_F(CFakeCameraNetworkTest, shouldHaveThePixelFormatThatTheTestSets)
{
    EXPECT_EQ(Connect(m_color)->GetFormat().kind, PixelKind::Bayer8);
    EXPECT_EQ(Connect(m_grey)->GetFormat().kind, PixelKind::Mono8);

    const CameraFormat format{.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Other, .sPixelFormat = "BayerRG12", .bytesPerFrame = 10'027'008};
    m_color.SetFormat(format);

    EXPECT_EQ(Connect(m_color)->GetFormat(), format);
}

TEST_F(CFakeCameraNetworkTest, shouldLetTwoDisconnectionsOverlap)
{
    std::unique_ptr<ILiveCamera> pGrey = Connect(m_grey);
    std::unique_ptr<ILiveCamera> pColor = Connect(m_color);
    // Neither of the two ends before both have begun.
    std::latch disconnecting{2};
    m_grey.SetOnDisconnect([&disconnecting] { disconnecting.arrive_and_wait(); });
    m_color.SetOnDisconnect([&disconnecting] { disconnecting.arrive_and_wait(); });

    std::jthread other{[&pGrey] { pGrey.reset(); }};
    pColor.reset();
    other.join();

    EXPECT_TRUE(disconnecting.try_wait());
    EXPECT_FALSE(m_grey.IsConnected());
    EXPECT_FALSE(m_color.IsConnected());
}

TEST_F(CFakeCameraNetworkTest, shouldTellTheValueAndTheRangeOfEverySetting)
{
    const SettingValue exposure{.value = 20.0, .minimum = 0.1, .maximum = 5000.0};
    m_color.SetValue(CameraSetting::Exposure, exposure);
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);

    EXPECT_EQ(pCamera->Read(CameraSetting::Exposure), exposure);
    for (const CameraSetting setting : {CameraSetting::Exposure, CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue})
    {
        const std::expected<SettingValue, CameraError> value = pCamera->Read(setting);
        ASSERT_TRUE(value.has_value());
        EXPECT_LT(value->minimum, value->maximum);
        EXPECT_GE(value->value, value->minimum);
        EXPECT_LE(value->value, value->maximum);
    }
}

TEST_F(CFakeCameraNetworkTest, shouldHaveAWhiteBalanceOnlyWithColor)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_EQ(GetErrorKind(pCamera->Read(CameraSetting::BalanceRed)), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(pCamera->Write(CameraSetting::BalanceBlue, 50.0)), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(pCamera->StartWhiteBalance()), CameraErrorKind::Failed);
}

TEST_F(CFakeCameraNetworkTest, shouldTakeOnlyValuesWithinTheRange)
{
    m_grey.SetValue(CameraSetting::Gain, {.value = 1.0, .minimum = 0.0, .maximum = 20.8});
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_EQ(GetErrorKind(pCamera->Write(CameraSetting::Gain, 20.9)), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(pCamera->Write(CameraSetting::Gain, -0.1)), CameraErrorKind::Failed);
    EXPECT_EQ(m_grey.GetValue(CameraSetting::Gain).value, 1.0);

    EXPECT_TRUE(pCamera->Write(CameraSetting::Gain, 20.8).has_value());
    EXPECT_EQ(m_grey.GetValue(CameraSetting::Gain).value, 20.8);
}

TEST_F(CFakeCameraNetworkTest, shouldRefuseTheSettingsThatTheTestSets)
{
    const SettingValue before = m_grey.GetValue(CameraSetting::Exposure);
    m_grey.SetWriteResult(CameraSetting::Exposure, std::unexpected{REFUSED});
    m_grey.SetReadResult(CameraSetting::Gain, std::unexpected{CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "no answer"}});
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_EQ(GetErrorKind(pCamera->Write(CameraSetting::Exposure, 5.0)), CameraErrorKind::Failed);
    EXPECT_EQ(pCamera->Read(CameraSetting::Exposure), before);
    EXPECT_EQ(GetErrorKind(pCamera->Read(CameraSetting::Gain)), CameraErrorKind::TimedOut);

    m_grey.SetWriteResult(CameraSetting::Exposure, {});
    EXPECT_TRUE(pCamera->Write(CameraSetting::Exposure, 5.0).has_value());
}

TEST_F(CFakeCameraNetworkTest, shouldRunTheCodeOfTheTestInEveryWrite)
{
    const SettingValue before = m_grey.GetValue(CameraSetting::Gain);
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    m_grey.SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"broken"}; });
    EXPECT_THROW((void)pCamera->Write(CameraSetting::Gain, 6.0), std::runtime_error);
    EXPECT_EQ(m_grey.GetValue(CameraSetting::Gain), before);

    // The code can use the camera, which does not have the new value yet.
    std::optional<double> valueMeanwhile;
    m_grey.SetOnWrite([this, &valueMeanwhile](CameraSetting setting, double) { valueMeanwhile = m_grey.GetValue(setting).value; });
    EXPECT_TRUE(pCamera->Write(CameraSetting::Gain, 6.0).has_value());
    EXPECT_EQ(valueMeanwhile, before.value);
    EXPECT_EQ(m_grey.GetValue(CameraSetting::Gain).value, 6.0);
}

TEST_F(CFakeCameraNetworkTest, shouldChangeAnotherValueWithTheWrittenOne)
{
    m_grey.SetFollower(CameraSetting::Exposure, CameraSetting::FrameRate, [](double exposureMs) { return SettingValue{.value = 1000.0 / exposureMs, .minimum = 1.0, .maximum = 1000.0 / exposureMs}; });
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_TRUE(pCamera->Write(CameraSetting::Exposure, 100.0).has_value());

    EXPECT_EQ(pCamera->Read(CameraSetting::Exposure)->value, 100.0);
    EXPECT_EQ(pCamera->Read(CameraSetting::FrameRate), (SettingValue{.value = 10.0, .minimum = 1.0, .maximum = 10.0}));
}

TEST_F(CFakeCameraNetworkTest, shouldUseAnotherValueThanItGotWhenASettingFollowsItself)
{
    m_grey.SetFollower(CameraSetting::Gain, CameraSetting::Gain, [](double gainDb) { return SettingValue{.value = std::floor(gainDb), .minimum = 0.0, .maximum = 20.0}; });
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    EXPECT_TRUE(pCamera->Write(CameraSetting::Gain, 3.7).has_value());

    EXPECT_EQ(pCamera->Read(CameraSetting::Gain)->value, 3.0);
}

TEST_F(CFakeCameraNetworkTest, shouldTimeOutEverywhereWhenTheCameraDoesNotAnswer)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pCamera->RequestImage().has_value());
    m_color.SetResponding(false);
    m_grey.SetResponding(false);

    EXPECT_EQ(GetErrorKind(pCamera->Read(CameraSetting::Exposure)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->Write(CameraSetting::Exposure, 5.0)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->StartWhiteBalance()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->IsWhiteBalanceRunning()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->StopWhiteBalance()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->ReadShooting()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->RestoreShooting({}, true)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->ReadClockSync()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->WriteClockSync(true)), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->ReadClock()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous, {})), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(pCamera->ReadLostFrameCount()), CameraErrorKind::TimedOut);
    EXPECT_EQ(GetErrorKind(Open(m_grey)), CameraErrorKind::TimedOut);

    m_color.SetResponding(true);
    EXPECT_TRUE(pCamera->Read(CameraSetting::Exposure).has_value());
}

TEST_F(CFakeCameraNetworkTest, shouldFailOnlyWhereTheTestWantsIt)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    const std::vector<TaskCall> calls{
        {CameraTask::StartWhiteBalance, [&pCamera] { return GetErrorKind(pCamera->StartWhiteBalance()); }},
        {CameraTask::IsWhiteBalanceRunning, [&pCamera] { return GetErrorKind(pCamera->IsWhiteBalanceRunning()); }},
        {CameraTask::StopWhiteBalance, [&pCamera] { return GetErrorKind(pCamera->StopWhiteBalance()); }},
        {CameraTask::ReadShooting, [&pCamera] { return GetErrorKind(pCamera->ReadShooting()); }},
        {CameraTask::RestoreShooting, [&pCamera] { return GetErrorKind(pCamera->RestoreShooting({}, true)); }},
        {CameraTask::ReadClockSync, [&pCamera] { return GetErrorKind(pCamera->ReadClockSync()); }},
        {CameraTask::WriteClockSync, [&pCamera] { return GetErrorKind(pCamera->WriteClockSync(true)); }},
        {CameraTask::ReadClock, [&pCamera] { return GetErrorKind(pCamera->ReadClock()); }},
        {CameraTask::Shoot, [&pCamera] { return GetErrorKind(pCamera->Shoot(ShootingMode::OnRequest, {})); }},
        {CameraTask::RequestImage, [&pCamera] { return GetErrorKind(pCamera->RequestImage()); }},
        {CameraTask::ReadLostFrameCount, [&pCamera] { return GetErrorKind(pCamera->ReadLostFrameCount()); }},
    };

    for (const auto& [task, run] : calls)
    {
        EXPECT_EQ(run(), std::nullopt);
        m_color.SetTaskResult(task, std::unexpected{REFUSED});
        EXPECT_EQ(run(), CameraErrorKind::Failed);
        m_color.SetTaskResult(task, {});
        EXPECT_EQ(run(), std::nullopt);
    }
}

TEST_F(CFakeCameraNetworkTest, shouldAdjustTheWhiteBalanceOnce)
{
    m_color.SetBalanced(41.0, 77.0);
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);
    EXPECT_FALSE(*pCamera->IsWhiteBalanceRunning());

    EXPECT_TRUE(pCamera->StartWhiteBalance().has_value());
    EXPECT_FALSE(*pCamera->IsWhiteBalanceRunning());

    EXPECT_EQ(pCamera->Read(CameraSetting::BalanceRed)->value, 41.0);
    EXPECT_EQ(pCamera->Read(CameraSetting::BalanceBlue)->value, 77.0);
}

TEST_F(CFakeCameraNetworkTest, shouldAdjustTheWhiteBalanceUntilItIsStoppedWhenTheTestWantsIt)
{
    const SettingValue red = m_color.GetValue(CameraSetting::BalanceRed);
    m_color.SetBalanceEnds(false);
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_color);

    EXPECT_TRUE(pCamera->StartWhiteBalance().has_value());
    EXPECT_TRUE(*pCamera->IsWhiteBalanceRunning());
    EXPECT_TRUE(*pCamera->IsWhiteBalanceRunning());

    EXPECT_TRUE(pCamera->StopWhiteBalance().has_value());
    EXPECT_FALSE(*pCamera->IsWhiteBalanceRunning());
    EXPECT_EQ(m_color.GetValue(CameraSetting::BalanceRed), red);
}

TEST_F(CFakeCameraNetworkTest, shouldGetTheShootingSetupBackThatItHad)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    const std::expected<ShootingSetup, CameraError> before = pCamera->ReadShooting();
    ASSERT_TRUE(before.has_value());

    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, {}).has_value());
    const ShootingSetup continuous = m_grey.GetShooting();
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    const ShootingSetup onRequest = m_grey.GetShooting();

    EXPECT_NE(continuous, *before);
    EXPECT_NE(onRequest, *before);
    EXPECT_NE(onRequest, continuous);
    EXPECT_TRUE(pCamera->RestoreShooting(*before, false).has_value());
    EXPECT_EQ(m_grey.GetShooting(), *before);
}

TEST_F(CFakeCameraNetworkTest, shouldStartWithTheShootingSetupThatTheTestSets)
{
    const ShootingSetup setup{.sMode = "On", .sSignalSource = "Line2"};
    m_grey.SetShooting(setup);

    EXPECT_EQ(Connect(m_grey)->ReadShooting(), setup);
}

TEST_F(CFakeCameraNetworkTest, shouldKeepMatchingItsClockAfterItIsDisconnected)
{
    std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_EQ(pCamera->ReadClockSync(), false);
    EXPECT_TRUE(pCamera->WriteClockSync(true).has_value());
    EXPECT_TRUE(m_grey.IsClockSyncOn());
    pCamera.reset();
    EXPECT_EQ(Connect(m_grey)->ReadClockSync(), true);

    m_grey.SetClockSync(false);
    EXPECT_EQ(Connect(m_grey)->ReadClockSync(), false);
}

TEST_F(CFakeCameraNetworkTest, shouldNotTouchTheClockSyncThatItRefusesToChange)
{
    m_grey.SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});

    EXPECT_FALSE(Connect(m_grey)->WriteClockSync(true).has_value());
    EXPECT_FALSE(m_grey.IsClockSyncOn());
}

TEST_F(CFakeCameraNetworkTest, shouldTellTheClockThatTheTestSetsOnlyWhileItMatchesItsOwn)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_TRUE(pCamera->WriteClockSync(true).has_value());
    EXPECT_EQ(pCamera->ReadClock().value(), std::nullopt);

    m_grey.SetClock("CLOCK1");
    EXPECT_EQ(pCamera->ReadClock().value(), "CLOCK1");
    EXPECT_TRUE(pCamera->WriteClockSync(false).has_value());
    EXPECT_EQ(pCamera->ReadClock().value(), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldSendAnImageOnlyWhenTheTestDoes)
{
    std::vector<CameraFrame> frames;
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, [&frames](const CameraFrame& frame) { frames.push_back(frame); })
                    .has_value());
    EXPECT_THAT(frames, IsEmpty());

    const CameraFrame sent{.image = cv::Mat(4, 6, CV_8UC1, cv::Scalar{200}), .cameraTimeNs = 123, .receivedAt = std::chrono::steady_clock::time_point{seconds{42}}};
    EXPECT_TRUE(m_grey.SendFrame(sent));

    ASSERT_THAT(frames, SizeIs(1));
    EXPECT_EQ(frames.front().image.data, sent.image.data);
    EXPECT_EQ(frames.front().cameraTimeNs, 123);
    EXPECT_EQ(frames.front().receivedAt, sent.receivedAt);
}

TEST_F(CFakeCameraNetworkTest, shouldSendNoImageToAProgramThatDoesNotReceiveAny)
{
    size_t count = 0;
    const FrameHandler onFrame = [&count](const CameraFrame&) { ++count; };

    EXPECT_FALSE(m_grey.SendFrame({}));
    std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_FALSE(m_grey.SendFrame({}));
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, onFrame).has_value());
    EXPECT_FALSE(m_grey.SendFrame({}));
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, onFrame).has_value());
    EXPECT_TRUE(m_grey.SendFrame({}));
    pCamera.reset();
    EXPECT_FALSE(m_grey.SendFrame({}));

    EXPECT_EQ(count, 1U);
}

TEST_F(CFakeCameraNetworkTest, shouldStillSendImagesAfterTheShootingSetupIsRestored)
{
    size_t count = 0;
    std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    const ShootingSetup before = m_grey.GetShooting();
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, [&count](const CameraFrame&) { ++count; }).has_value());

    EXPECT_TRUE(pCamera->RestoreShooting(before, false).has_value());
    EXPECT_TRUE(m_grey.SendFrame({}));
    pCamera.reset();
    EXPECT_FALSE(m_grey.SendFrame({}));

    EXPECT_EQ(count, 1U);
}

TEST_F(CFakeCameraNetworkTest, shouldGiveOneImageForEachRequest)
{
    const std::unique_ptr<ILiveCamera> pColor = Connect(m_color);
    const std::unique_ptr<ILiveCamera> pGrey = Connect(m_grey);
    EXPECT_TRUE(pColor->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pGrey->Shoot(ShootingMode::OnRequest, {}).has_value());

    EXPECT_TRUE(pColor->RequestImage().has_value());
    EXPECT_TRUE(pGrey->RequestImage().has_value());

    EXPECT_EQ(pColor->WaitForImage(seconds{5})->image.type(), CV_8UC3);
    EXPECT_EQ(pGrey->WaitForImage(seconds{5})->image.type(), CV_8UC1);
    // There was no other request.
    EXPECT_EQ(GetErrorKind(pGrey->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
}

TEST_F(CFakeCameraNetworkTest, shouldAnswerEachRequestAsTheTestSets)
{
    m_grey.SetAnswer([](size_t number) -> std::expected<CameraFrame, CameraError> {
                         if (number == 2)
                         {
                             return std::unexpected{REFUSED};
                         }
                         if (number == 3)
                         {
                             throw std::runtime_error{"broken"};
                         }
                         return CameraFrame{.image = cv::Mat(1, 1, CV_8UC1, cv::Scalar{static_cast<double>(number)})}; });
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());

    EXPECT_TRUE(pCamera->RequestImage().has_value());
    EXPECT_EQ(pCamera->WaitForImage(seconds{5})->image.at<uint8_t>(0, 0), 1);
    EXPECT_TRUE(pCamera->RequestImage().has_value());
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::Failed);
    EXPECT_TRUE(pCamera->RequestImage().has_value());
    EXPECT_THROW((void)pCamera->WaitForImage(seconds{5}), std::runtime_error);

    // The numbers start again each time that the camera begins to shoot on request.
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pCamera->RequestImage().has_value());
    EXPECT_EQ(pCamera->WaitForImage(seconds{5})->image.at<uint8_t>(0, 0), 1);
}

TEST_F(CFakeCameraNetworkTest, shouldRunTheCodeOfTheTestInEveryShoot)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);

    m_grey.SetOnShoot([](ShootingMode) { throw std::runtime_error{"broken"}; });
    EXPECT_THROW((void)pCamera->Shoot(ShootingMode::Continuous, {}), std::runtime_error);

    // The code can use the camera, which has not changed yet, and decide what it does with this call.
    const ShootingSetup before = m_grey.GetShooting();
    m_grey.SetOnShoot([this, &before](ShootingMode mode) {
        EXPECT_EQ(m_grey.GetShooting(), before);
        m_grey.SetTaskResult(CameraTask::Shoot, mode == ShootingMode::OnSignal ? std::expected<void, CameraError>{std::unexpect, REFUSED} : std::expected<void, CameraError>{});
    });
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::OnSignal, {})), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(pCamera->Shoot(ShootingMode::Continuous, {})), std::nullopt);
}

TEST_F(CFakeCameraNetworkTest, shouldHaveOtherKeysOfASignalOnlyAfterItShotOnSignal)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    const ShootingSetup before = m_grey.GetShooting();
    for (const ShootingMode mode : {ShootingMode::Continuous, ShootingMode::OnRequest})
    {
        EXPECT_TRUE(pCamera->Shoot(mode, {}).has_value());
        EXPECT_EQ(m_grey.GetShooting().signalGroupKey, before.signalGroupKey);
        EXPECT_EQ(m_grey.GetShooting().signalGroupMask, before.signalGroupMask);
        EXPECT_EQ(m_grey.GetSignalDeviceKey(), 0);
    }

    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnSignal, {}).has_value());
    const ShootingSetup onSignal = m_grey.GetShooting();
    EXPECT_NE(onSignal.signalGroupKey, before.signalGroupKey);
    EXPECT_NE(onSignal.signalGroupMask, before.signalGroupMask);
    EXPECT_NE(m_grey.GetSignalDeviceKey(), 0);

    // They stay until the camera gets its own back.
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, {}).has_value());
    EXPECT_TRUE(pCamera->RestoreShooting(before, false).has_value());
    EXPECT_EQ(m_grey.GetShooting(), (ShootingSetup{.sMode = before.sMode, .sSignalSource = before.sSignalSource, .signalGroupKey = onSignal.signalGroupKey, .signalGroupMask = onSignal.signalGroupMask}));
    EXPECT_NE(m_grey.GetSignalDeviceKey(), 0);
    EXPECT_TRUE(pCamera->RestoreShooting(before, true).has_value());
    EXPECT_EQ(m_grey.GetShooting(), before);
    EXPECT_EQ(m_grey.GetSignalDeviceKey(), 0);
}

TEST_F(CFakeCameraNetworkTest, shouldTakeRequestsOnlyWhenItShootsOnRequest)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), CameraErrorKind::Failed);

    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pCamera->RequestImage().has_value());
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, {}).has_value());

    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::Failed);

    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnSignal, {}).has_value());
    EXPECT_EQ(GetErrorKind(pCamera->RequestImage()), CameraErrorKind::Failed);
}

TEST_F(CFakeCameraNetworkTest, shouldDropTheRequestedImageWhenTheShootingStartsAgain)
{
    const std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pCamera->RequestImage().has_value());

    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());

    EXPECT_EQ(GetErrorKind(pCamera->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
}

TEST_F(CFakeCameraNetworkTest, shouldCountTheLostImagesOfEachConnection)
{
    std::unique_ptr<ILiveCamera> pCamera = Connect(m_grey);
    EXPECT_EQ(*pCamera->ReadLostFrameCount(), 0U);

    m_grey.SetLostFrameCount(37);
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::OnRequest, {}).has_value());
    EXPECT_TRUE(pCamera->Shoot(ShootingMode::Continuous, {}).has_value());
    EXPECT_EQ(*pCamera->ReadLostFrameCount(), 37U);

    pCamera.reset();
    pCamera = Connect(m_grey);
    EXPECT_EQ(*pCamera->ReadLostFrameCount(), 0U);
}

/** @brief Three cameras that wait for a signal: a grey one and a color one on the first port, and a color one on the second. */
class CFakeSignalTest : public CFakeCameraNetworkTest
{
protected:
    void SetUp() override
    {
        for (ILiveCamera* const pCamera : {m_pGrey.get(), m_pColor.get(), m_pDistant.get()})
        {
            ASSERT_TRUE(pCamera->Shoot(ShootingMode::OnSignal, {}).has_value());
        }
    }

    /** @brief Send a signal through each of several ports and remember the time of the first one. */
    std::expected<void, CameraError> SendSignals(const std::vector<std::string>& portIds)
    {
        return m_network.SendSignals(portIds, [this](steady_clock::time_point sentAt) {
            ++m_sendingCount;
            m_sentAt = sentAt;
        });
    }

    /** @brief Take the image that a camera has already sent, which has to be there. */
    [[nodiscard]] static CameraFrame TakeImage(ILiveCamera& camera)
    {
        return camera.WaitForImage(milliseconds{0}).value();
    }

    /** @brief Tell whether the next image of a camera is missing. */
    [[nodiscard]] static bool IsImageMissing(ILiveCamera& camera)
    {
        return GetErrorKind(camera.WaitForImage(milliseconds{0})) == CameraErrorKind::TimedOut;
    }

    const std::string m_sPortId = "adapter-b";
    const std::string m_sDistantPortId = "adapter-a";
    CFakeLiveCamera& m_distant = m_network.GetCamera("SERIAL6");
    std::unique_ptr<ILiveCamera> m_pGrey = Connect(m_grey);
    std::unique_ptr<ILiveCamera> m_pColor = Connect(m_color);
    std::unique_ptr<ILiveCamera> m_pDistant = Connect(m_distant);
    size_t m_sendingCount = 0;
    steady_clock::time_point m_sentAt;
};

TEST_F(CFakeSignalTest, shouldGiveOneImageOfEachCameraThatWaitsAtThePort)
{
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());

    EXPECT_EQ(m_sendingCount, 1U);
    EXPECT_EQ(TakeImage(*m_pGrey).image.type(), CV_8UC1);
    EXPECT_EQ(TakeImage(*m_pColor).image.type(), CV_8UC3);
    EXPECT_TRUE(IsImageMissing(*m_pGrey));
    EXPECT_TRUE(IsImageMissing(*m_pColor));
    EXPECT_TRUE(IsImageMissing(*m_pDistant));
}

TEST_F(CFakeSignalTest, shouldGiveNoImageOfACameraThatDoesNotWaitForASignal)
{
    EXPECT_TRUE(m_pGrey->Shoot(ShootingMode::OnRequest, {}).has_value());
    m_pColor.reset();
    m_distant.SetResponding(false);

    EXPECT_TRUE(SendSignals({m_sPortId, m_sDistantPortId}).has_value());

    EXPECT_TRUE(IsImageMissing(*m_pGrey));
    m_pColor = Connect(m_color);
    EXPECT_TRUE(m_pColor->Shoot(ShootingMode::OnSignal, {}).has_value());
    EXPECT_TRUE(IsImageMissing(*m_pColor));
    m_distant.SetResponding(true);
    EXPECT_TRUE(IsImageMissing(*m_pDistant));
}

TEST_F(CFakeSignalTest, shouldGiveNoImageOfACameraThatTheTestKeepsFromAnswering)
{
    m_grey.SetSignalAnswer(std::nullopt);
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());
    EXPECT_EQ(GetErrorKind(m_pGrey->WaitForImage(seconds{5})), CameraErrorKind::TimedOut);
    EXPECT_FALSE(IsImageMissing(*m_pColor));

    m_grey.SetSignalAnswer(SignalAnswer{});
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());
    EXPECT_FALSE(IsImageMissing(*m_pGrey));
}

TEST_F(CFakeSignalTest, shouldWriteTheEndOfTheExposureIntoTheImage)
{
    m_grey.SetValue(CameraSetting::Exposure, {.value = 13.936, .minimum = 0.01, .maximum = 16'000.0});
    m_color.SetValue(CameraSetting::Exposure, {.value = 111.289, .minimum = 0.01, .maximum = 16'000.0});
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());
    const int64_t greyStartNs = TakeImage(*m_pGrey).cameraTimeNs - 13'936'000;
    EXPECT_EQ(TakeImage(*m_pColor).cameraTimeNs - 111'289'000, greyStartNs);
    EXPECT_EQ(std::to_string(greyStartNs).size(), 19U);

    m_color.SetSignalAnswer(SignalAnswer{.lateness = std::chrono::microseconds{340}});
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());
    const int64_t laterStartNs = TakeImage(*m_pGrey).cameraTimeNs - 13'936'000;
    EXPECT_GT(laterStartNs, greyStartNs);
    EXPECT_EQ(TakeImage(*m_pColor).cameraTimeNs - 111'289'000, laterStartNs + 340'000);
}

TEST_F(CFakeSignalTest, shouldTellWhenTheImageArrivedWithoutWaitingForIt)
{
    m_grey.SetSignalAnswer(SignalAnswer{.arrivalTime = seconds{2}, .imageSize = {20, 10}});
    const steady_clock::time_point before = steady_clock::now();

    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());
    const CameraFrame frame = TakeImage(*m_pGrey);

    EXPECT_LT(steady_clock::now() - before, seconds{2});
    EXPECT_EQ(frame.receivedAt - m_sentAt, seconds{2});
    EXPECT_EQ(frame.image.size(), cv::Size(20, 10));
    EXPECT_GT(TakeImage(*m_pColor).receivedAt, m_sentAt);
}

TEST_F(CFakeSignalTest, shouldDropTheImageOfASignalWhenTheShootingStartsAgain)
{
    EXPECT_TRUE(SendSignals({m_sPortId}).has_value());

    EXPECT_TRUE(m_pGrey->Shoot(ShootingMode::OnSignal, {}).has_value());

    EXPECT_TRUE(IsImageMissing(*m_pGrey));
}

TEST_F(CFakeSignalTest, shouldWriteDownThePortsInTheOrderOfTheirSignals)
{
    const size_t callCount = m_network.GetCalls().size();

    (void)SendSignals({m_sPortId, m_sDistantPortId});
    (void)SendSignals({m_sDistantPortId});
    (void)m_pGrey->WaitForImage(seconds{5});

    const std::vector<std::string> calls = m_network.GetCalls();
    EXPECT_THAT(std::vector<std::string>(calls.begin() + static_cast<std::ptrdiff_t>(callCount), calls.end()), ElementsAre("SendSignals adapter-b adapter-a", "SendSignals adapter-a", "SERIAL1 WaitForImage 5000ms"));
}

TEST_F(CFakeSignalTest, shouldStillSendThroughTheOtherPortWhenOneFails)
{
    m_network.SetSignalResult(m_sDistantPortId, std::unexpected{REFUSED});

    EXPECT_EQ(GetErrorKind(SendSignals({m_sPortId, m_sDistantPortId})), CameraErrorKind::Failed);
    EXPECT_EQ(m_sendingCount, 1U);
    EXPECT_FALSE(IsImageMissing(*m_pGrey));
    EXPECT_TRUE(IsImageMissing(*m_pDistant));

    m_network.SetSignalResult(m_sDistantPortId, {});
    EXPECT_EQ(GetErrorKind(SendSignals({m_sPortId, m_sDistantPortId})), std::nullopt);
    EXPECT_FALSE(IsImageMissing(*m_pDistant));
}

TEST_F(CFakeSignalTest, shouldNotTellThatItSendsWhenNoPortCan)
{
    m_network.SetSignalResult(m_sPortId, std::unexpected{REFUSED});

    EXPECT_EQ(GetErrorKind(SendSignals({m_sPortId})), CameraErrorKind::Failed);
    EXPECT_EQ(GetErrorKind(SendSignals({"adapter-c"})), CameraErrorKind::Failed);
    EXPECT_EQ(m_sendingCount, 0U);
    EXPECT_TRUE(IsImageMissing(*m_pGrey));
}
