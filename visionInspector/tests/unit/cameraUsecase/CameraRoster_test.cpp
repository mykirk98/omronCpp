#include "CameraRoster.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraRow.h"
#include "CameraSettings.h"
#include "CameraStatus.h"
#include "CheckedCamera.h"
#include "ConnectedRoster.h"
#include "FakeCameraNetwork.h"
#include "FakeRosterObserver.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"
#include "SyncSet.h"

using std::chrono::milliseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;
using testing::ElementsAre;
using testing::Field;
using testing::FieldsAre;
using testing::IsEmpty;
using testing::Matcher;
using testing::Optional;
using testing::Pair;
using testing::SizeIs;
using testing::UnorderedElementsAre;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};
static constexpr seconds LONG_ENOUGH{60};   // For another thread, so that a test which would hang ends.
static constexpr milliseconds A_MOMENT{20}; // In which another thread gets as far as it can.
static const CameraError REFUSED{.kind = CameraErrorKind::Failed, .sCause = "refused by the test"};

/** @brief Tell why a camera is not lent, or nothing when it is. */
static std::optional<LendRefusal> GetRefusal(const std::expected<CCheckedCamera*, LendRefusal>& lent)
{
    return lent ? std::nullopt : std::optional{lent.error()};
}

/** @brief Match a camera of a set that captures with the others, or that is missing for a reason. */
static Matcher<SetMember> IsMember(const std::string& sSerialNumber, std::optional<MissingReason> missing = std::nullopt)
{
    return FieldsAre(Field(&CameraDescriptor::sSerialNumber, sSerialNumber), missing);
}

/** @brief Tell what a task is about, such as `Connect SERIAL1`. */
static std::string Describe(const LinkTask& task)
{
    if (const auto* const pClose = std::get_if<CloseTask>(&task))
    {
        return "Close " + pClose->pCamera->GetCamera().sSerialNumber;
    }

    if (const auto* const pDrop = std::get_if<DropTask>(&task))
    {
        return "Drop " + pDrop->camera.sSerialNumber;
    }

    if (const auto* const pConnect = std::get_if<ConnectTask>(&task))
    {
        return "Connect " + pConnect->camera.sSerialNumber;
    }

    return "Reconnect " + std::get<ReconnectTask>(task).camera.sSerialNumber;
}

/** @brief The list of the nine cameras, which were found and none of which is connected at first. */
class CCameraRosterTest : public testing::Test
{
protected:
    /** @brief Tell how a camera is doing. */
    [[nodiscard]] CameraStatus GetStatus(const std::string& sSerialNumber) const
    {
        return m_connected.GetRow(sSerialNumber).status;
    }

    /** @brief Tell whether a camera is checked. */
    [[nodiscard]] bool IsChecked(const std::string& sSerialNumber) const
    {
        return m_connected.GetRow(sSerialNumber).bChecked;
    }

    /** @brief List the serial numbers as the observer got them last. */
    [[nodiscard]] std::vector<std::string> GetSerialNumbers() const
    {
        std::vector<std::string> serialNumbers;
        for (const CameraRow& row : m_connected.GetRosterObserver().GetCalls().back().rows)
        {
            serialNumbers.push_back(row.camera.sSerialNumber);
        }

        return serialNumbers;
    }

    /** @brief Take the next task, end the connection that it holds and describe it, or tell that there is none. */
    [[nodiscard]] std::string TakeTask(steady_clock::time_point now = START)
    {
        const std::optional<LinkTask> task = m_roster.TakeLinkTask(now);
        return task ? Describe(*task) : "nothing";
    }

    /** @brief Take the next task, which must be of a type. */
    template <typename Task>
    [[nodiscard]] Task Take(steady_clock::time_point now = START)
    {
        std::optional<LinkTask> task = m_roster.TakeLinkTask(now);
        return std::get<Task>(std::move(task.value()));
    }

    /** @brief Search and find only some of the cameras. */
    void FindOnly(const std::vector<std::string>& serialNumbers)
    {
        NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
        std::erase_if(survey.cameras, [&serialNumbers](const FoundCamera& found) { return !std::ranges::contains(serialNumbers, found.camera.sSerialNumber); });
        std::erase_if(survey.ports, [&survey](const PortInfo& port) { return !std::ranges::contains(survey.cameras, port.sId, &FoundCamera::sPortId); });
        m_roster.ReplaceFound(survey);
    }

    /** @brief Connect to cameras in this order. */
    void Connect(const std::vector<std::string>& serialNumbers)
    {
        for (const std::string& sSerialNumber : serialNumbers)
        {
            m_connected.Connect(sSerialNumber, START);
        }
    }

    /** @brief Use the cameras of the set that has begun, and list their serial numbers, or get nothing when it has none any more. */
    [[nodiscard]] std::optional<std::vector<std::string>> UseSet()
    {
        std::vector<std::string> serialNumbers;
        const bool bUsed = m_roster.UseSet([&serialNumbers](std::span<CCheckedCamera* const> cameras) {
            for (CCheckedCamera* const pCamera : cameras)
            {
                EXPECT_EQ(pCamera->ReadLostCount(), 0);
                serialNumbers.push_back(pCamera->GetCamera().sSerialNumber);
            }
        });
        return bUsed ? std::optional{serialNumbers} : std::nullopt;
    }

    /** @brief Ask for `SERIAL1` in another thread, and expect that it waits. */
    [[nodiscard]] std::future<std::optional<LendRefusal>> StartToLend(std::stop_token stopToken = {})
    {
        std::future<std::optional<LendRefusal>> refusal = std::async(std::launch::async, [this, stopToken] {
            const std::optional<LendRefusal> result = GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + LONG_ENOUGH, stopToken));
            // The inspection connects to the camera itself then, which works only when nobody else is connected.
            EXPECT_FALSE(result == LendRefusal::NotChecked && m_connected.GetCamera("SERIAL1").IsConnected());
            return result;
        });
        EXPECT_TRUE(IsWaiting(refusal));
        return refusal;
    }

    /** @brief Tell whether another thread still waits for `SERIAL1`. */
    [[nodiscard]] static bool IsWaiting(const std::future<std::optional<LendRefusal>>& refusal)
    {
        return refusal.wait_for(A_MOMENT) == std::future_status::timeout;
    }

    CConnectedRoster m_connected;
    CCameraRoster& m_roster = m_connected.GetRoster();
};

TEST_F(CCameraRosterTest, shouldListTheFoundCamerasInTheOrderOfTheirNames)
{
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL7", "SERIAL8", "SERIAL9"));
    const CameraRow row = m_connected.GetRow("SERIAL3");
    EXPECT_EQ(row.camera, m_connected.GetCamera("SERIAL3").GetCamera());
    EXPECT_EQ(row.status, CameraStatus::Found);
    EXPECT_FALSE(row.bChecked);
    EXPECT_EQ(row.format, std::nullopt);
    EXPECT_EQ(m_connected.GetRosterObserver().GetCalls().back().selectedSerialNumber, std::nullopt);
}

TEST_F(CCameraRosterTest, shouldListCamerasWithTheSameNameInTheOrderOfTheirSerialNumbers)
{
    const auto find = [](const std::string& sSerialNumber) { return FoundCamera{.camera = {.sSerialNumber = sSerialNumber, .sTableName = "Front"}, .sPortId = "adapter-a"}; };

    m_roster.ReplaceFound({.cameras = {find("C"), find("B")}, .ports = {{.sId = "adapter-a", .sName = "en5"}}});
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("B", "C"));
    m_roster.ReplaceFound({.cameras = {find("B"), find("C"), find("A")}, .ports = {{.sId = "adapter-a", .sName = "en5"}}});
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("A", "B", "C"));
}

TEST_F(CCameraRosterTest, shouldNumberThePortsOfTheListInTheOrderOfTheirNames)
{
    EXPECT_EQ(m_connected.GetRow("SERIAL5").iPortNumber, 1);
    EXPECT_EQ(m_connected.GetRow("SERIAL6").iPortNumber, 2);
    const std::vector<NumberedPort> ports = m_roster.GetPorts();
    ASSERT_THAT(ports, SizeIs(2));
    EXPECT_EQ(ports[0].iNumber, 1);
    EXPECT_EQ(ports[0].port.sName, "en5");
    EXPECT_EQ(ports[0].port.linkBitsPerSecond, 1'000'000'000);
    EXPECT_EQ(ports[1].iNumber, 2);
    EXPECT_EQ(ports[1].port.sName, "en7");
}

TEST_F(CCameraRosterTest, shouldNumberOnlyPortsWithACamera)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    survey.ports.push_back({.sId = "adapter-c", .sName = "en10"});
    survey.ports.push_back({.sId = "adapter-d", .sName = "en6"});
    std::ranges::find(survey.cameras, "SERIAL1", [](const FoundCamera& found) { return found.camera.sSerialNumber; })->sPortId = "adapter-c";

    m_roster.ReplaceFound(survey);
    EXPECT_EQ(m_connected.GetRow("SERIAL1").iPortNumber, 3);
    EXPECT_THAT(m_roster.GetPorts(), SizeIs(3));

    FindOnly({"SERIAL8"});
    EXPECT_EQ(m_connected.GetRow("SERIAL8").iPortNumber, 1);
    ASSERT_THAT(m_roster.GetPorts(), SizeIs(1));
    EXPECT_EQ(m_roster.GetPorts()[0].port.sName, "en7");
}

TEST_F(CCameraRosterTest, shouldListACameraOnceOnTheFirstPortThatFoundIt)
{
    const CameraDescriptor camera{.sSerialNumber = "SERIAL1", .sModelName = "MODEL", .sTableName = "Front"};
    const std::vector<PortInfo> ports{{.sId = "adapter-a", .sName = "en7"}, {.sId = "adapter-b", .sName = "en5"}};

    m_roster.ReplaceFound({.cameras = {{.camera = camera, .sPortId = "adapter-a"}, {.camera = camera, .sPortId = "adapter-b"}}, .ports = ports});
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL1"));
    ASSERT_THAT(m_roster.GetPorts(), SizeIs(1));
    EXPECT_EQ(m_roster.GetPorts()[0].port.sId, "adapter-b");

    // The other port finds it first this time, which is not a change that a person should see.
    const size_t callCount = m_connected.GetRosterObserver().GetCalls().size();
    m_roster.ReplaceFound({.cameras = {{.camera = camera, .sPortId = "adapter-b"}, {.camera = camera, .sPortId = "adapter-a"}}, .ports = ports});
    EXPECT_EQ(m_roster.GetPorts()[0].port.sId, "adapter-b");
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(callCount));
}

TEST_F(CCameraRosterTest, shouldTellWhichCamerasAnotherProgramUses)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    std::ranges::find(survey.cameras, "SERIAL2", [](const FoundCamera& found) { return found.camera.sSerialNumber; })->bInUse = true;

    m_roster.ReplaceFound(survey);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::InUse);
    EXPECT_FALSE(IsChecked("SERIAL2"));
    EXPECT_FALSE(m_roster.Check("SERIAL2"));
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::InUse);

    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Found);
}

TEST_F(CCameraRosterTest, shouldDropLinesThatASearchDoesNotFindExceptThoseInUseByThisProgram)
{
    Connect({"SERIAL1", "SERIAL3", "SERIAL8"});
    m_roster.MarkLost("SERIAL3", START);
    ASSERT_TRUE(m_roster.Check("SERIAL4"));
    m_roster.BeginInspection("SERIAL5");
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL1", START, {})), std::nullopt);

    FindOnly({"SERIAL6"});
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL1", "SERIAL3", "SERIAL4", "SERIAL5", "SERIAL6", "SERIAL8"));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_EQ(GetStatus("SERIAL3"), CameraStatus::Lost);
    EXPECT_EQ(GetStatus("SERIAL4"), CameraStatus::Connecting);
    EXPECT_EQ(GetStatus("SERIAL5"), CameraStatus::Inspecting);
    EXPECT_EQ(GetStatus("SERIAL8"), CameraStatus::Connected);
}

TEST_F(CCameraRosterTest, shouldKeepThePortsOfTheCamerasThatStayAfterASearchThatFailed)
{
    Connect({"SERIAL8"});

    m_roster.ReplaceFound({});
    EXPECT_THAT(GetSerialNumbers(), ElementsAre("SERIAL8"));
    EXPECT_EQ(m_connected.GetRow("SERIAL8").iPortNumber, 1);
    ASSERT_THAT(m_roster.GetPorts(), SizeIs(1));
    EXPECT_EQ(m_roster.GetPorts()[0].port.sName, "en7");
}

TEST_F(CCameraRosterTest, shouldKeepTheStatusOfACameraOfItsOwnThatASearchFinds)
{
    Connect({"SERIAL1"});
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    FoundCamera& found = *std::ranges::find(survey.cameras, "SERIAL1", [](const FoundCamera& candidate) { return candidate.camera.sSerialNumber; });
    // The search may see that this program controls it. Its cable is in another port now.
    found.bInUse = true;
    found.sPortId = "adapter-a";

    m_roster.ReplaceFound(survey);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_TRUE(IsChecked("SERIAL1"));
    EXPECT_EQ(m_connected.GetRow("SERIAL1").iPortNumber, 2);
}

TEST_F(CCameraRosterTest, shouldBeEmptyWhenItHasNeitherAFoundNorACheckedCamera)
{
    EXPECT_FALSE(m_roster.IsEmpty());
    Connect({"SERIAL1"});
    m_roster.ReplaceFound({});
    EXPECT_FALSE(m_roster.IsEmpty());

    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    m_roster.ReplaceFound({});
    EXPECT_TRUE(m_roster.IsEmpty());
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls().back().rows, IsEmpty());
    EXPECT_THAT(m_roster.GetPorts(), IsEmpty());
}

TEST_F(CCameraRosterTest, shouldTellTheObserverOnlyWhatChanged)
{
    const size_t callCount = m_connected.GetRosterObserver().GetCalls().size();

    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    m_roster.Refuse("SERIAL1");
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(callCount));

    m_roster.Select("SERIAL1");
    m_roster.Select("SERIAL1");
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(callCount + 1));
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    ASSERT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(callCount + 2));
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls().back().rows, SizeIs(9));
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls().back().selectedSerialNumber, Optional(std::string{"SERIAL1"}));
}

TEST_F(CCameraRosterTest, shouldSelectACameraOfTheList)
{
    EXPECT_EQ(m_roster.GetSelected(), std::nullopt);

    m_roster.Select("SERIAL2");
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls().back().selectedSerialNumber, Optional(std::string{"SERIAL2"}));

    m_roster.Select("SERIAL0");
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
}

TEST_F(CCameraRosterTest, shouldSelectACheckedCameraWhenTheLineOfTheSelectedOneGoesAway)
{
    Connect({"SERIAL3", "SERIAL2"});
    m_roster.Select("SERIAL9");

    FindOnly({"SERIAL1"});
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
}

TEST_F(CCameraRosterTest, shouldConnectOneCameraAfterTheOtherInTheOrderInWhichTheyWereChecked)
{
    EXPECT_TRUE(m_roster.Check("SERIAL5"));
    EXPECT_TRUE(m_roster.Check("SERIAL1"));
    EXPECT_TRUE(m_roster.Check("SERIAL8"));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_TRUE(IsChecked("SERIAL1"));

    EXPECT_EQ(TakeTask(), "Connect SERIAL5");
    EXPECT_EQ(TakeTask(), "Connect SERIAL1");
    EXPECT_EQ(TakeTask(), "Connect SERIAL8");
    EXPECT_EQ(TakeTask(), "nothing");
}

TEST_F(CCameraRosterTest, shouldCheckOnlyACameraThatIsFound)
{
    Connect({"SERIAL1", "SERIAL3"});
    m_roster.MarkLost("SERIAL3", START);
    ASSERT_TRUE(m_roster.Check("SERIAL4"));
    m_roster.BeginInspection("SERIAL5");
    const size_t callCount = m_connected.GetRosterObserver().GetCalls().size();

    for (const std::string sSerialNumber : {"SERIAL0", "SERIAL1", "SERIAL3", "SERIAL4", "SERIAL5"})
    {
        EXPECT_FALSE(m_roster.Check(sSerialNumber)) << sSerialNumber;
    }
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls(), SizeIs(callCount));
}

TEST_F(CCameraRosterTest, shouldSelectACameraThatIsConnected)
{
    m_roster.Select("SERIAL1");
    ASSERT_TRUE(m_roster.Check("SERIAL3"));
    ASSERT_EQ(TakeTask(), "Connect SERIAL3");

    EXPECT_EQ(m_roster.Admit(m_connected.Open("SERIAL3"), START), nullptr);
    const CameraRow row = m_connected.GetRow("SERIAL3");
    EXPECT_EQ(row.status, CameraStatus::Connected);
    EXPECT_TRUE(row.bChecked);
    ASSERT_TRUE(row.format.has_value());
    EXPECT_EQ(row.format->iWidth, 2448);
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL3"}));
    EXPECT_EQ(TakeTask(), "nothing");
}

TEST_F(CCameraRosterTest, shouldRemoveTheCheckOfACameraThatCannotBeConnected)
{
    Connect({"SERIAL2"});
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    m_roster.Select("SERIAL1");
    ASSERT_EQ(TakeTask(), "Connect SERIAL1");

    m_roster.Refuse("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
    EXPECT_EQ(TakeTask(), "nothing");
    EXPECT_TRUE(m_roster.Check("SERIAL1"));
}

TEST_F(CCameraRosterTest, shouldForgetACameraThatIsUncheckedBeforeItsTurn)
{
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    ASSERT_TRUE(m_roster.Check("SERIAL2"));

    EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    EXPECT_EQ(TakeTask(), "Connect SERIAL2");
    EXPECT_EQ(TakeTask(), "nothing");
}

TEST_F(CCameraRosterTest, shouldStopATryToConnectWhenTheCheckIsRemoved)
{
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    const auto task = Take<ConnectTask>();
    EXPECT_FALSE(task.unchecked.stop_requested());

    EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
    EXPECT_TRUE(task.unchecked.stop_requested());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    // Nothing more until the try has ended.
    EXPECT_FALSE(m_roster.Uncheck("SERIAL1"));
    EXPECT_FALSE(m_roster.Check("SERIAL1"));
    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);

    m_roster.Refuse("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    EXPECT_FALSE(Take<ConnectTask>().unchecked.stop_requested());
}

TEST_F(CCameraRosterTest, shouldGiveBackACameraWhoseCheckWasRemovedWhileItWasBeingConnected)
{
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    ASSERT_EQ(TakeTask(), "Connect SERIAL1");
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    const std::unique_ptr<CCheckedCamera> pCamera = m_roster.Admit(m_connected.Open("SERIAL1"), START);
    ASSERT_NE(pCamera, nullptr);
    EXPECT_EQ(pCamera->GetCamera().sSerialNumber, "SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_EQ(m_roster.GetSelected(), std::nullopt);
    EXPECT_FALSE(m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }));
}

TEST_F(CCameraRosterTest, shouldDisconnectAConnectedCameraWhoseCheckIsRemoved)
{
    Connect({"SERIAL1"});

    EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    EXPECT_FALSE(m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }));
    // The thread that disconnects does it, not the one that removes the check.
    EXPECT_TRUE(m_connected.GetCamera("SERIAL1").IsConnected());
    auto task = Take<CloseTask>();
    EXPECT_EQ(task.pCamera->GetCamera().sSerialNumber, "SERIAL1");
    EXPECT_TRUE(task.pCamera->Restore());
    task.pCamera.reset();
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(TakeTask(), "nothing");
}

TEST_F(CCameraRosterTest, shouldSelectTheFirstCheckedCameraWhenTheSelectedOneLosesItsCheck)
{
    Connect({"SERIAL4", "SERIAL2", "SERIAL9", "SERIAL1"});
    m_roster.MarkLost("SERIAL2", START);

    EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
    EXPECT_THAT(m_connected.GetRosterObserver().GetCalls().back().selectedSerialNumber, Optional(std::string{"SERIAL2"}));

    // Another one than the selected camera.
    m_roster.Select("SERIAL9");
    EXPECT_TRUE(m_roster.Uncheck("SERIAL4"));
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL9"}));
    EXPECT_TRUE(m_roster.Uncheck("SERIAL9"));
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
    EXPECT_TRUE(m_roster.Uncheck("SERIAL2"));
    EXPECT_EQ(m_roster.GetSelected(), std::nullopt);
}

TEST_F(CCameraRosterTest, shouldUncheckOnlyACheckedCamera)
{
    m_roster.BeginInspection("SERIAL5");

    EXPECT_FALSE(m_roster.Uncheck("SERIAL0"));
    EXPECT_FALSE(m_roster.Uncheck("SERIAL1"));
    EXPECT_FALSE(m_roster.Uncheck("SERIAL5"));
    EXPECT_EQ(GetStatus("SERIAL5"), CameraStatus::Inspecting);
}

TEST_F(CCameraRosterTest, shouldGiveAwayTheConnectionOfALostCameraAndKeepTheCamera)
{
    Connect({"SERIAL1", "SERIAL2"});

    m_roster.MarkLost("SERIAL1", START);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_TRUE(IsChecked("SERIAL1"));
    EXPECT_TRUE(m_connected.GetRow("SERIAL1").format.has_value());
    EXPECT_FALSE(m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }));
    EXPECT_TRUE(m_connected.GetCamera("SERIAL1").IsConnected());
    auto task = Take<DropTask>();
    EXPECT_EQ(task.camera.sSerialNumber, "SERIAL1");
    ASSERT_NE(task.pDead, nullptr);
    task.pDead.reset();
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(TakeTask(), "nothing");
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connected);
}

TEST_F(CCameraRosterTest, shouldLoseOnlyAConnectedCamera)
{
    ASSERT_TRUE(m_roster.Check("SERIAL2"));

    m_roster.MarkLost("SERIAL0", START);
    m_roster.MarkLost("SERIAL1", START);
    m_roster.MarkLost("SERIAL2", START);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connecting);
}

TEST_F(CCameraRosterTest, shouldTryALostCameraAgainEveryTenSeconds)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    ASSERT_EQ(TakeTask(), "Drop SERIAL1");

    EXPECT_EQ(TakeTask(START + seconds{10} - milliseconds{1}), "nothing");
    EXPECT_EQ(TakeTask(START + seconds{12}), "Reconnect SERIAL1");
    EXPECT_EQ(TakeTask(START + seconds{22} - milliseconds{1}), "nothing");
    EXPECT_EQ(TakeTask(START + seconds{22}), "Reconnect SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
}

TEST_F(CCameraRosterTest, shouldTryEachLostCameraAlsoWhenATryTakesLong)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL3"})
    {
        m_roster.MarkLost(sSerialNumber, START);
    }
    m_connected.Settle(START);

    // Each try takes five seconds, so the first camera is due again before the last one had its turn.
    EXPECT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL1");
    EXPECT_EQ(TakeTask(START + seconds{15}), "Reconnect SERIAL2");
    EXPECT_EQ(TakeTask(START + seconds{20}), "Reconnect SERIAL3");
    EXPECT_EQ(TakeTask(START + seconds{25}), "Reconnect SERIAL1");
}

TEST_F(CCameraRosterTest, shouldGoOnWithALostCameraThatIsConnectedAgain)
{
    Connect({"SERIAL1", "SERIAL2"});
    m_roster.MarkLost("SERIAL1", START);
    ASSERT_EQ(TakeTask(), "Drop SERIAL1");
    ASSERT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL1");
    m_connected.GetCamera("SERIAL1").SetWriteResult(CameraSetting::Gain, std::unexpected{REFUSED});
    m_connected.GetCamera("SERIAL1").SetValue(CameraSetting::Gain, {.value = 1.5, .minimum = 0.0, .maximum = 20.8});
    m_connected.GetCamera("SERIAL1").SetClockSync(false);
    m_connected.GetCamera("SERIAL1").SetTaskResult(CameraTask::WriteClockSync, std::unexpected{REFUSED});

    const std::optional<NotResent> notResent = m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START + seconds{11});
    ASSERT_TRUE(notResent.has_value());
    EXPECT_THAT(notResent->settings, ElementsAre(CameraSetting::Gain));
    EXPECT_EQ(notResent->used.gain.value, 1.5);
    EXPECT_TRUE(notResent->bClockSync);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    // A person may look at another camera while this one comes back.
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL2"}));
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera& camera) { EXPECT_TRUE(camera.Restore()); }));
    EXPECT_EQ(TakeTask(START + seconds{60}), "nothing");
}

TEST_F(CCameraRosterTest, shouldTellTheFormatThatALostCameraCameBackWith)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    CameraFormat smaller = m_connected.GetRow("SERIAL1").format.value();
    smaller.iHeight = 540;
    m_connected.GetCamera("SERIAL1").SetFormat(smaller);

    m_connected.Settle(START + CCameraRoster::RETRY_INTERVAL);
    EXPECT_EQ(m_connected.GetRow("SERIAL1").format, smaller);
}

TEST_F(CCameraRosterTest, shouldStopToConnectALostCameraAgainWhenItsCheckIsRemoved)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    ASSERT_EQ(TakeTask(), "Drop SERIAL1");
    const auto task = Take<ReconnectTask>(START + seconds{10});
    EXPECT_FALSE(task.unchecked.stop_requested());

    EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
    EXPECT_TRUE(task.unchecked.stop_requested());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    // The stop came too late for the try.
    EXPECT_EQ(m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START + seconds{11}), std::nullopt);
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_EQ(TakeTask(START + seconds{60}), "Close SERIAL1");
    EXPECT_EQ(TakeTask(START + seconds{60}), "nothing");
}

TEST_F(CCameraRosterTest, shouldDisconnectACameraWhoseCheckIsRemovedWhileItGetsItsValuesAgain)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    m_connected.Settle(START);
    m_connected.GetCamera("SERIAL1").SetOnWrite([this](CameraSetting, double) {
        static_cast<void>(m_roster.Uncheck("SERIAL1"));
        EXPECT_EQ(TakeTask(), "nothing");
    });

    EXPECT_EQ(m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START + seconds{10}), std::nullopt);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    m_connected.GetCamera("SERIAL1").SetOnWrite({});
    EXPECT_TRUE(Take<CloseTask>().pCamera->Restore());
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
}

TEST_F(CCameraRosterTest, shouldGiveAwayAConnectionThatBrokeWithAnUnexpectedError)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    m_connected.Settle(START);
    m_connected.GetCamera("SERIAL1").SetOnWrite([](CameraSetting, double) { throw std::runtime_error{"unexpected"}; });

    EXPECT_THROW(static_cast<void>(m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START + seconds{10})), std::runtime_error);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    m_connected.GetCamera("SERIAL1").SetOnWrite({});
    m_connected.Settle(START + seconds{20});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
}

TEST_F(CCameraRosterTest, shouldRestoreALostCameraThatAnswersWhenItsCheckIsRemovedAtOnce)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    EXPECT_TRUE(Take<CloseTask>().pCamera->Restore());
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(TakeTask(START + seconds{60}), "nothing");
}

TEST_F(CCameraRosterTest, shouldEndConnectionsBeforeItStartsNewOnes)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4"});
    m_roster.MarkLost("SERIAL1", START);
    m_connected.Settle(START);
    ASSERT_TRUE(m_roster.Check("SERIAL5"));
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL4"));
    ASSERT_TRUE(m_roster.Uncheck("SERIAL3"));
    ASSERT_TRUE(m_roster.Check("SERIAL4"));

    EXPECT_EQ(TakeTask(START + seconds{10}), "Close SERIAL4");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Close SERIAL3");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Drop SERIAL2");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Connect SERIAL5");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Connect SERIAL4");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL1");
    EXPECT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL2");
    EXPECT_EQ(TakeTask(START + seconds{10}), "nothing");
}

TEST_F(CCameraRosterTest, shouldUseOnlyACameraThatIsConnected)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    ASSERT_TRUE(m_roster.Check("SERIAL4"));

    std::string sUsed;
    EXPECT_TRUE(m_roster.Use("SERIAL1", [&sUsed](CCheckedCamera& camera) { sUsed = camera.GetCamera().sSerialNumber; }));
    EXPECT_EQ(sUsed, "SERIAL1");
    for (const std::string sSerialNumber : {"SERIAL0", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5"})
    {
        EXPECT_FALSE(m_roster.Use(sSerialNumber, [](CCheckedCamera&) { ADD_FAILURE(); })) << sSerialNumber;
    }
}

TEST_F(CCameraRosterTest, shouldUseTheConnectedCamerasInTheOrderOfTheListWithTheirPortsAndTimes)
{
    m_connected.Connect("SERIAL8", START + seconds{1});
    m_connected.Connect("SERIAL2", START + seconds{2});
    m_connected.Connect("SERIAL5", START + seconds{3});
    m_connected.Connect("SERIAL1", START + seconds{4});
    m_connected.Connect("SERIAL3", START + seconds{5});
    m_roster.MarkLost("SERIAL5", START + seconds{10});
    m_connected.Settle(START + seconds{20});
    m_roster.MarkLost("SERIAL3", START + seconds{25});
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL8", START, {})), std::nullopt);
    m_roster.Return("SERIAL8", START + seconds{30});

    struct UsedCamera
    {
        std::string sSerialNumber;
        int iPortNumber = 0;
        steady_clock::time_point connectedAt;
    };
    std::vector<UsedCamera> used;
    EXPECT_TRUE(m_roster.UseEachConnected([&used](CCheckedCamera& camera, int iPortNumber, steady_clock::time_point connectedAt) {
        used.push_back({.sSerialNumber = camera.GetCamera().sSerialNumber, .iPortNumber = iPortNumber, .connectedAt = connectedAt});
    }));
    EXPECT_THAT(used, ElementsAre(FieldsAre("SERIAL1", 1, START + seconds{4}),
                                  FieldsAre("SERIAL2", 1, START + seconds{2}),
                                  FieldsAre("SERIAL5", 1, START + seconds{20}),
                                  FieldsAre("SERIAL8", 2, START + seconds{30})));
}

TEST_F(CCameraRosterTest, shouldGiveACameraToOneThreadAtATime)
{
    static constexpr int USES_PER_THREAD = 300;
    Connect({"SERIAL1"});
    std::atomic<int> usingCount{0};
    std::atomic<int> useCount{0};
    const auto useOften = [&] {
        for (int i = 0; i < USES_PER_THREAD; ++i)
        {
            EXPECT_TRUE(m_roster.Use("SERIAL1", [&](CCheckedCamera& camera) {
                EXPECT_EQ(++usingCount, 1);
                static_cast<void>(camera.ReadLostCount());
                std::this_thread::yield();
                --usingCount;
                ++useCount;
            }));
        }
    };

    std::jthread first{useOften};
    std::jthread second{useOften};
    first.join();
    second.join();
    EXPECT_EQ(useCount, 2 * USES_PER_THREAD);
}

TEST_F(CCameraRosterTest, shouldLetOtherThreadsUseTheListAndOtherCamerasMeanwhile)
{
    Connect({"SERIAL1", "SERIAL2"});

    EXPECT_TRUE(m_roster.Use("SERIAL1", [this](CCheckedCamera&) {
        // Hangs when the other thread has to wait for this one.
        std::async(std::launch::async, [this] {
            EXPECT_TRUE(m_roster.Use("SERIAL2", [](CCheckedCamera&) {}));
            m_roster.Select("SERIAL3");
            EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL3"}));
            m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
            EXPECT_TRUE(m_roster.Check("SERIAL4"));
            EXPECT_EQ(TakeTask(), "Connect SERIAL4");
            EXPECT_EQ(m_roster.Admit(m_connected.Open("SERIAL4"), START), nullptr);
        }).get();
    }));
}

TEST_F(CCameraRosterTest, shouldLetTheUserOfACameraTellThatItIsLost)
{
    Connect({"SERIAL1", "SERIAL2"});

    EXPECT_TRUE(m_roster.UseEachConnected([this](CCheckedCamera& camera, int, steady_clock::time_point) {
        const std::string sSerialNumber = camera.GetCamera().sSerialNumber;
        m_roster.MarkLost(sSerialNumber, START);
        EXPECT_EQ(GetStatus(sSerialNumber), CameraStatus::Lost);
        // The caller may still ask the camera something, so its connection stays until then.
        EXPECT_EQ(TakeTask(START + seconds{10}), sSerialNumber == "SERIAL1" ? "nothing" : "Drop SERIAL1");
        EXPECT_EQ(camera.ReadLostCount(), 0);
    }));
    EXPECT_EQ(TakeTask(), "Drop SERIAL2");
}

TEST_F(CCameraRosterTest, shouldKeepACameraWhoseCheckIsRemovedUntilItsUserIsDone)
{
    Connect({"SERIAL1"});

    EXPECT_TRUE(m_roster.Use("SERIAL1", [this](CCheckedCamera& camera) {
        EXPECT_TRUE(m_roster.Uncheck("SERIAL1"));
        EXPECT_TRUE(m_roster.Check("SERIAL1"));
        // A new connection cannot begin before the old one has ended.
        EXPECT_EQ(TakeTask(), "nothing");
        EXPECT_EQ(camera.ReadLostCount(), 0);
    }));
    EXPECT_EQ(TakeTask(), "Close SERIAL1");
    EXPECT_EQ(TakeTask(), "Connect SERIAL1");
}

TEST_F(CCameraRosterTest, shouldTakeACameraBackFromAUserThatFails)
{
    Connect({"SERIAL1"});

    EXPECT_THROW(m_roster.Use("SERIAL1", [](CCheckedCamera&) { throw std::runtime_error{"unexpected"}; }), std::runtime_error);
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera&) {}));
}

TEST_F(CCameraRosterTest, shouldNotWaitForACameraThatIsNoLongerConnected)
{
    Connect({"SERIAL1"});

    EXPECT_TRUE(m_roster.Use("SERIAL1", [this](CCheckedCamera&) {
        std::future<bool> second = std::async(std::launch::async, [this] { return m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }); });
        std::this_thread::sleep_for(A_MOMENT);
        m_roster.MarkLost("SERIAL1", START);
        // Neither ends in time when the other thread waits until this one is done.
        EXPECT_FALSE(second.get());
        EXPECT_EQ(std::async(std::launch::async, [this] { return GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + LONG_ENOUGH, {})); }).get(), LendRefusal::Lost);
    }));
}

TEST_F(CCameraRosterTest, shouldLendAConnectedCameraAndTakeItBack)
{
    Connect({"SERIAL1"});

    const std::expected<CCheckedCamera*, LendRefusal> lent = m_roster.Lend("SERIAL1", START, {});
    ASSERT_EQ(GetRefusal(lent), std::nullopt);
    EXPECT_EQ((*lent)->GetCamera().sSerialNumber, "SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_TRUE(IsChecked("SERIAL1"));
    EXPECT_FALSE(m_roster.Uncheck("SERIAL1"));
    EXPECT_FALSE(m_roster.Check("SERIAL1"));
    m_roster.MarkLost("SERIAL1", START);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_EQ(TakeTask(START + seconds{60}), "nothing");

    m_roster.Return("SERIAL1", START + seconds{5});
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    EXPECT_TRUE(IsChecked("SERIAL1"));
    EXPECT_TRUE(m_roster.Use("SERIAL1", [&lent](CCheckedCamera& camera) { EXPECT_EQ(&camera, *lent); }));
    EXPECT_TRUE(m_connected.GetCamera("SERIAL1").IsConnected());
}

TEST_F(CCameraRosterTest, shouldNotWaitForACameraThatItCannotLend)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    const steady_clock::time_point begin = steady_clock::now();

    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", begin + LONG_ENOUGH, {})), LendRefusal::Lost);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Lost);
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL2", begin + LONG_ENOUGH, {})), LendRefusal::NotChecked);
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Found);
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL0", begin + LONG_ENOUGH, {})), LendRefusal::NotChecked);
    EXPECT_LT(steady_clock::now() - begin, LONG_ENOUGH / 2);
}

/** @brief A camera that is just being connected, so that a lender has to wait. */
class CConnectingCameraTest : public CCameraRosterTest
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(m_roster.Check("SERIAL1"));
        ASSERT_EQ(TakeTask(), "Connect SERIAL1");
    }
};

TEST_F(CConnectingCameraTest, shouldLendTheCameraOnceItIsConnected)
{
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    EXPECT_EQ(m_roster.Admit(m_connected.Open("SERIAL1"), START), nullptr);
    EXPECT_EQ(refusal.get(), std::nullopt);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CConnectingCameraTest, shouldNotLendTheCameraWhenItCannotBeConnected)
{
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    m_roster.Refuse("SERIAL1");
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CConnectingCameraTest, shouldWaitForTheEndOfTheTryAlsoWhenTheCheckIsRemoved)
{
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    std::unique_ptr<CCheckedCamera> pCamera = m_roster.Admit(m_connected.Open("SERIAL1"), START);
    ASSERT_NE(pCamera, nullptr);
    EXPECT_TRUE(IsWaiting(refusal));
    pCamera.reset();
    EXPECT_EQ(TakeTask(), "nothing");
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CConnectingCameraTest, shouldNotWaitLongerThanTheDeadline)
{
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + A_MOMENT, {})), LendRefusal::TimedOut);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
}

TEST_F(CConnectingCameraTest, shouldNotWaitAnyLongerAfterAStop)
{
    std::stop_source stopSource;
    std::future<std::optional<LendRefusal>> refusal = StartToLend(stopSource.get_token());

    stopSource.request_stop();
    EXPECT_EQ(refusal.get(), LendRefusal::Stopped);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
}

TEST_F(CConnectingCameraTest, shouldNotWaitAnyLongerWhenAllCamerasAreGivenAway)
{
    // The program ends before the turn of this camera.
    ASSERT_TRUE(m_roster.Check("SERIAL2"));
    std::future<std::optional<LendRefusal>> refusal = std::async(std::launch::async, [this] { return GetRefusal(m_roster.Lend("SERIAL2", steady_clock::now() + LONG_ENOUGH, {})); });
    EXPECT_EQ(refusal.wait_for(A_MOMENT), std::future_status::timeout);

    EXPECT_THAT(m_roster.TakeAll(), IsEmpty());
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CConnectingCameraTest, shouldGiveUpWhenTheInspectionConnectedToTheCameraFirst)
{
    ASSERT_TRUE(m_roster.Check("SERIAL2"));

    m_roster.BeginInspection("SERIAL1");
    m_roster.BeginInspection("SERIAL2");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Inspecting);
    EXPECT_EQ(TakeTask(), "nothing");
    m_roster.Refuse("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CConnectingCameraTest, shouldNotMistakeTheEndOfAnOldTryForThatOfANewOne)
{
    m_roster.BeginInspection("SERIAL1");
    m_roster.EndInspection("SERIAL1");
    ASSERT_TRUE(m_roster.Check("SERIAL1"));

    // The first try ends only now.
    m_roster.Refuse("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connecting);
    EXPECT_TRUE(IsChecked("SERIAL1"));
    EXPECT_EQ(TakeTask(), "Connect SERIAL1");
}

TEST_F(CCameraRosterTest, shouldStopATryToConnectWhenTheInspectionHasTheCamera)
{
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    const auto task = Take<ConnectTask>();

    m_roster.BeginInspection("SERIAL1");
    EXPECT_TRUE(task.unchecked.stop_requested());
}

TEST_F(CCameraRosterTest, shouldLendACameraOnlyAfterItsUserIsDone)
{
    Connect({"SERIAL1"});
    std::atomic<bool> bDone = false;
    std::future<std::optional<LendRefusal>> refusal;

    EXPECT_TRUE(m_roster.Use("SERIAL1", [&](CCheckedCamera&) {
        refusal = std::async(std::launch::async, [&] {
            const std::optional<LendRefusal> result = GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + LONG_ENOUGH, {}));
            EXPECT_TRUE(bDone);
            return result;
        });
        EXPECT_EQ(refusal.wait_for(A_MOMENT), std::future_status::timeout);
        bDone = true;
    }));
    EXPECT_EQ(refusal.get(), std::nullopt);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CCameraRosterTest, shouldLetTheInspectionConnectOnlyAfterTheOldConnectionHasEnded)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    auto task = Take<CloseTask>();
    EXPECT_TRUE(IsWaiting(refusal));
    task.pCamera.reset();
    EXPECT_EQ(TakeTask(), "nothing");
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldWaitForTheEndOfAConnectionAlsoWhenTheLineIsGone)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    m_roster.ReplaceFound({});

    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    m_connected.Settle(START);
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldWaitForTheEndOfADeadConnectionWhoseCameraIsNoLongerChecked)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    auto task = Take<DropTask>();
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    task.pDead.reset();
    // What is left has no connection, so the inspection does not have to wait for it.
    const auto rest = Take<CloseTask>();
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldWaitForTheEndOfATryToConnectALostCameraThatIsNoLongerChecked)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    m_connected.Settle(START);
    ASSERT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL1");
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    EXPECT_EQ(m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START + seconds{11}), std::nullopt);
    EXPECT_EQ(TakeTask(START + seconds{11}), "Close SERIAL1");
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldNotWaitForALostCameraWithoutAConnectionThatIsNoLongerChecked)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    m_connected.Settle(START);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));

    // The thread of the tasks may be busy with another camera for a long time.
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", START, {})), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldLendACameraThatIsCheckedAgainOnceItsNewConnectionWorks)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    ASSERT_TRUE(m_roster.Check("SERIAL1"));

    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    m_connected.Settle(START);
    EXPECT_EQ(refusal.get(), std::nullopt);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CCameraRosterTest, shouldNotWaitForAConnectionThatIsGivenAwayWithAllOthers)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    std::future<std::optional<LendRefusal>> refusal = std::async(std::launch::async, [this] { return GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + LONG_ENOUGH, {})); });
    EXPECT_TRUE(IsWaiting(refusal));

    // The program ends, so it does not matter that the inspection cannot connect.
    std::future<std::vector<std::unique_ptr<CCheckedCamera>>> cameras;
    EXPECT_TRUE(m_roster.Use("SERIAL2", [&](CCheckedCamera&) {
        cameras = std::async(std::launch::async, [this] { return m_roster.TakeAll(); });
        EXPECT_TRUE(IsWaiting(refusal));
    }));
    EXPECT_THAT(cameras.get(), SizeIs(2));
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldTakeTheLastTaskForDoneWhenAllCamerasAreGivenAway)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    ASSERT_EQ(TakeTask(), "Close SERIAL1");
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    EXPECT_THAT(m_roster.TakeAll(), IsEmpty());
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldStopWaitingForTheEndOfAConnectionAfterAStop)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    std::stop_source stopSource;
    std::future<std::optional<LendRefusal>> refusal = StartToLend(stopSource.get_token());

    stopSource.request_stop();
    EXPECT_EQ(refusal.get(), LendRefusal::Stopped);
}

TEST_F(CCameraRosterTest, shouldShowThatTheInspectionConnectedToACameraItself)
{
    NetworkSurvey survey = CFakeCameraNetwork::GetSurvey();
    std::ranges::find(survey.cameras, "SERIAL2", [](const FoundCamera& found) { return found.camera.sSerialNumber; })->bInUse = true;
    m_roster.ReplaceFound(survey);
    Connect({"SERIAL3"});
    m_roster.Select("SERIAL1");

    // Another program has let go of the second one since the search.
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2"})
    {
        m_roster.BeginInspection(sSerialNumber);
        EXPECT_EQ(GetStatus(sSerialNumber), CameraStatus::Inspecting);
        EXPECT_FALSE(IsChecked(sSerialNumber));
        m_roster.EndInspection(sSerialNumber);
        EXPECT_EQ(GetStatus(sSerialNumber), CameraStatus::Found);
    }
    EXPECT_THAT(m_roster.GetSelected(), Optional(std::string{"SERIAL1"}));
}

TEST_F(CCameraRosterTest, shouldRememberAnInspectionOfACameraThatIsNotInTheList)
{
    // A search did not find the camera while the inspection connected to it.
    m_roster.ReplaceFound({});
    m_roster.BeginInspection("SERIAL1");
    EXPECT_TRUE(m_roster.IsEmpty());

    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
    EXPECT_FALSE(IsChecked("SERIAL1"));
    EXPECT_FALSE(m_roster.Check("SERIAL1"));
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Found);
    m_roster.EndInspection("SERIAL1");
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
    EXPECT_TRUE(m_roster.Check("SERIAL1"));
}

TEST_F(CCameraRosterTest, shouldForgetAnInspectionThatEndedBeforeTheCameraWasFoundAgain)
{
    m_roster.ReplaceFound({});
    m_roster.BeginInspection("SERIAL1");
    m_roster.EndInspection("SERIAL1");

    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Found);
}

TEST_F(CCameraRosterTest, shouldBeginASetOnlyWithAConnectedCamera)
{
    EXPECT_FALSE(m_roster.BeginSet().has_value());
    Connect({"SERIAL1", "SERIAL2"});
    m_roster.MarkLost("SERIAL1", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), std::nullopt);
    EXPECT_FALSE(m_roster.BeginSet().has_value());

    m_roster.Return("SERIAL2", START);
    EXPECT_TRUE(m_roster.BeginSet().has_value());
}

TEST_F(CCameraRosterTest, shouldBeginASetOnlyAfterTheLastOneHasEnded)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    EXPECT_FALSE(m_roster.BeginSet().has_value());

    m_roster.EndSet(START);
    EXPECT_TRUE(m_roster.BeginSet().has_value());
}

TEST_F(CCameraRosterTest, shouldNotBeginASetWhileACheckedCameraIsBeingConnected)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.Check("SERIAL2"));
    EXPECT_FALSE(m_roster.BeginSet().has_value());
    ASSERT_EQ(TakeTask(), "Connect SERIAL2");
    EXPECT_FALSE(m_roster.BeginSet().has_value());

    // The try goes on for a while, but nobody wants the camera any more.
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));
    ASSERT_EQ(GetStatus("SERIAL2"), CameraStatus::Connecting);
    const std::optional<SetParty> party = m_roster.BeginSet();
    ASSERT_TRUE(party.has_value());
    EXPECT_THAT(party->members, ElementsAre(IsMember("SERIAL1")));
}

TEST_F(CCameraRosterTest, shouldTellTheCheckedCamerasOfASetInTheOrderOfTheList)
{
    Connect({"SERIAL8", "SERIAL2", "SERIAL5", "SERIAL1", "SERIAL3"});
    m_roster.MarkLost("SERIAL5", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    m_roster.BeginInspection("SERIAL4");

    const std::optional<SetParty> party = m_roster.BeginSet();
    ASSERT_TRUE(party.has_value());
    EXPECT_THAT(party->members, ElementsAre(IsMember("SERIAL1"), IsMember("SERIAL2"), IsMember("SERIAL3", MissingReason::Inspecting), IsMember("SERIAL5", MissingReason::NotConnected), IsMember("SERIAL8")));
    EXPECT_EQ(party->members.front().camera, m_connected.GetCamera("SERIAL1").GetCamera());
}

TEST_F(CCameraRosterTest, shouldTellThePortsOfTheCamerasThatCaptureASetInTheOrderOfTheirNumbers)
{
    const auto getPortIds = [this] {
        const SetParty party = m_roster.BeginSet().value();
        m_roster.EndSet(START);
        return party.portIds;
    };
    Connect({"SERIAL8", "SERIAL9", "SERIAL2", "SERIAL3"});
    EXPECT_THAT(getPortIds(), ElementsAre("adapter-b", "adapter-a"));

    m_roster.MarkLost("SERIAL2", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    EXPECT_THAT(getPortIds(), ElementsAre("adapter-a"));
}

TEST_F(CCameraRosterTest, shouldCountHowOftenTheCheckedCamerasChanged)
{
    const auto getRevision = [this] {
        const SetParty party = m_roster.BeginSet().value();
        m_roster.EndSet(START);
        return party.checkRevision;
    };
    Connect({"SERIAL1", "SERIAL2"});
    const uint64_t first = getRevision();

    // The same cameras stay checked, whatever happens to them.
    m_roster.MarkLost("SERIAL1", START);
    EXPECT_EQ(getRevision(), first);
    m_connected.Settle(START + seconds{10});
    ASSERT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), std::nullopt);
    EXPECT_EQ(getRevision(), first);
    m_roster.Return("SERIAL2", START);
    m_roster.ReplaceFound({});
    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    EXPECT_FALSE(m_roster.Check("SERIAL1"));
    EXPECT_FALSE(m_roster.Uncheck("SERIAL3"));
    EXPECT_EQ(getRevision(), first);

    Connect({"SERIAL3"});
    EXPECT_EQ(getRevision(), first + 1);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL3"));
    EXPECT_EQ(getRevision(), first + 2);
    m_connected.Settle(START);

    // The program removes these checks itself.
    ASSERT_TRUE(m_roster.Check("SERIAL4"));
    ASSERT_EQ(TakeTask(), "Connect SERIAL4");
    m_roster.Refuse("SERIAL4");
    EXPECT_EQ(getRevision(), first + 4);
    ASSERT_TRUE(m_roster.Check("SERIAL5"));
    m_roster.BeginInspection("SERIAL5");
    EXPECT_EQ(getRevision(), first + 6);

    // These cameras have no check that could be removed.
    m_roster.BeginInspection("SERIAL6");
    m_roster.EndInspection("SERIAL6");
    EXPECT_EQ(getRevision(), first + 6);
    ASSERT_TRUE(m_roster.Check("SERIAL7"));
    ASSERT_EQ(TakeTask(), "Connect SERIAL7");
    ASSERT_TRUE(m_roster.Uncheck("SERIAL7"));
    m_roster.Refuse("SERIAL7");
    EXPECT_EQ(getRevision(), first + 8);
}

TEST_F(CCameraRosterTest, shouldGiveTheConnectedCamerasOfASetTogetherInTheOrderOfTheList)
{
    Connect({"SERIAL8", "SERIAL2", "SERIAL5", "SERIAL1", "SERIAL3"});
    m_roster.MarkLost("SERIAL5", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    EXPECT_EQ(UseSet(), std::nullopt);

    ASSERT_TRUE(m_roster.BeginSet().has_value());
    EXPECT_THAT(UseSet(), Optional(ElementsAre("SERIAL1", "SERIAL2", "SERIAL8")));
    m_roster.EndSet(START);
    EXPECT_EQ(UseSet(), std::nullopt);
}

TEST_F(CCameraRosterTest, shouldLeaveACameraOutOfASetThatIsConnectedOnlyAfterItWasRequested)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    m_roster.MarkLost("SERIAL2", START);
    m_connected.Settle(START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    ASSERT_EQ(TakeTask(START + seconds{10}), "Reconnect SERIAL2");
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    EXPECT_NE(m_roster.Readmit("SERIAL2", m_connected.GetCamera("SERIAL2").Open(seconds{5}, {}).value(), START + seconds{10}), std::nullopt);
    m_roster.Return("SERIAL3", START + seconds{10});
    ASSERT_EQ(GetStatus("SERIAL2"), CameraStatus::Connected);
    ASSERT_EQ(GetStatus("SERIAL3"), CameraStatus::Connected);
    EXPECT_THAT(UseSet(), Optional(ElementsAre("SERIAL1")));
}

TEST_F(CCameraRosterTest, shouldKeepACameraInASetAlsoWhenItsCheckIsRemoved)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));
    m_roster.ReplaceFound({});
    EXPECT_THAT(UseSet(), Optional(ElementsAre("SERIAL1", "SERIAL2")));
    m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
    ASSERT_TRUE(m_roster.Check("SERIAL1"));
    EXPECT_THAT(UseSet(), Optional(ElementsAre("SERIAL1", "SERIAL2")));
}

TEST_F(CCameraRosterTest, shouldGiveTheCamerasOfASetOnlyWhenNobodyUsesOneOfThemAnyMore)
{
    Connect({"SERIAL1", "SERIAL2"});
    std::atomic<bool> bDone = false;
    std::future<std::optional<std::vector<std::string>>> used;

    EXPECT_TRUE(m_roster.Use("SERIAL2", [&](CCheckedCamera&) {
        ASSERT_TRUE(m_roster.BeginSet().has_value());
        used = std::async(std::launch::async, [&] {
            const std::optional<std::vector<std::string>> serialNumbers = UseSet();
            EXPECT_TRUE(bDone);
            return serialNumbers;
        });
        EXPECT_EQ(used.wait_for(A_MOMENT), std::future_status::timeout);
        bDone = true;
    }));
    EXPECT_THAT(used.get(), Optional(ElementsAre("SERIAL1", "SERIAL2")));
}

TEST_F(CCameraRosterTest, shouldTakeTheCamerasOfASetBackFromAUserThatFails)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    EXPECT_THROW(static_cast<void>(m_roster.UseSet([](std::span<CCheckedCamera* const>) { throw std::runtime_error{"unexpected"}; })), std::runtime_error);
    m_roster.EndSet(START);
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera&) {}));
    EXPECT_TRUE(m_roster.Use("SERIAL2", [](CCheckedCamera&) {}));
}

TEST_F(CCameraRosterTest, shouldUseNoCameraInAnotherWayWhileASetIsCaptured)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), std::nullopt);
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    m_roster.Return("SERIAL2", START);
    const auto expectNone = [this] {
        // Hangs when this has to wait.
        EXPECT_FALSE(m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }));
        EXPECT_FALSE(m_roster.Use("SERIAL2", [](CCheckedCamera&) { ADD_FAILURE(); }));
        EXPECT_FALSE(m_roster.UseEachConnected([](CCheckedCamera&, int, steady_clock::time_point) { ADD_FAILURE(); }));
    };

    expectNone();
    EXPECT_TRUE(m_roster.UseSet([&expectNone](std::span<CCheckedCamera* const>) { expectNone(); }));
    expectNone();
    m_roster.EndSet(START);
    EXPECT_TRUE(m_roster.Use("SERIAL1", [](CCheckedCamera&) {}));
    EXPECT_TRUE(m_roster.UseEachConnected([](CCheckedCamera&, int, steady_clock::time_point) {}));
}

TEST_F(CCameraRosterTest, shouldTellThatASetIsCapturedAlsoWhenTheListIsEmpty)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    m_roster.ReplaceFound({});
    ASSERT_TRUE(m_roster.IsEmpty());

    EXPECT_FALSE(m_roster.UseEachConnected([](CCheckedCamera&, int, steady_clock::time_point) { ADD_FAILURE(); }));
}

TEST_F(CCameraRosterTest, shouldStopToUseTheConnectedCamerasWhenASetBegins)
{
    Connect({"SERIAL1", "SERIAL2"});
    std::vector<std::string> used;

    EXPECT_FALSE(m_roster.UseEachConnected([&](CCheckedCamera& camera, int, steady_clock::time_point) {
        used.push_back(camera.GetCamera().sSerialNumber);
        EXPECT_TRUE(m_roster.BeginSet().has_value());
    }));
    EXPECT_THAT(used, ElementsAre("SERIAL1"));
}

TEST_F(CCameraRosterTest, shouldNotWaitForACameraAnyLongerWhenASetBegins)
{
    Connect({"SERIAL1"});

    EXPECT_TRUE(m_roster.Use("SERIAL1", [this](CCheckedCamera&) {
        std::future<bool> second = std::async(std::launch::async, [this] { return m_roster.Use("SERIAL1", [](CCheckedCamera&) { ADD_FAILURE(); }); });
        EXPECT_EQ(second.wait_for(A_MOMENT), std::future_status::timeout);
        ASSERT_TRUE(m_roster.BeginSet().has_value());
        // Hangs when the other thread waits until this one is done.
        EXPECT_FALSE(second.get());
    }));
}

TEST_F(CCameraRosterTest, shouldPutEveryTaskOffUntilASetHasEnded)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4"});
    m_roster.MarkLost("SERIAL3", START);
    ASSERT_EQ(TakeTask(), "Drop SERIAL3");
    m_roster.MarkLost("SERIAL4", START);
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    ASSERT_TRUE(m_roster.Check("SERIAL5"));
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));
    ASSERT_TRUE(m_roster.Check("SERIAL2"));
    EXPECT_EQ(TakeTask(START + seconds{10}), "nothing");
    EXPECT_TRUE(m_roster.UseSet([this](std::span<CCheckedCamera* const>) { EXPECT_EQ(TakeTask(START + seconds{10}), "nothing"); }));
    EXPECT_EQ(TakeTask(START + seconds{10}), "nothing");
    EXPECT_TRUE(m_connected.GetCamera("SERIAL2").IsConnected());

    m_roster.EndSet(START + seconds{10});
    for (const std::string sTask : {"Close SERIAL2", "Drop SERIAL4", "Connect SERIAL5", "Connect SERIAL2", "Reconnect SERIAL3", "Reconnect SERIAL4"})
    {
        EXPECT_EQ(TakeTask(START + seconds{10}), sTask);
    }
}

TEST_F(CCameraRosterTest, shouldTellThatTheLastTaskHasEndedAlsoWhileASetIsCaptured)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    auto task = Take<CloseTask>();
    std::future<std::optional<LendRefusal>> refusal = StartToLend();
    ASSERT_TRUE(m_roster.BeginSet().has_value());

    task.pCamera.reset();
    EXPECT_EQ(TakeTask(), "nothing");
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldLendACameraOfASetOnlyAfterTheSetHasEnded)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    EXPECT_THAT(UseSet(), Optional(ElementsAre("SERIAL1")));
    EXPECT_TRUE(IsWaiting(refusal));
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
    m_roster.EndSet(START);
    EXPECT_EQ(refusal.get(), std::nullopt);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Inspecting);
}

TEST_F(CCameraRosterTest, shouldLetTheInspectionConnectToACameraOfASetOnlyAfterItIsDisconnected)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    ASSERT_TRUE(m_roster.Uncheck("SERIAL1"));
    std::future<std::optional<LendRefusal>> refusal = StartToLend();

    m_roster.EndSet(START);
    EXPECT_TRUE(IsWaiting(refusal));
    m_connected.Settle(START);
    EXPECT_EQ(refusal.get(), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldNotWaitForTheEndOfASetLongerThanTheDeadlineOrAfterAStop)
{
    Connect({"SERIAL1"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + A_MOMENT, {})), LendRefusal::TimedOut);

    std::stop_source stopSource;
    std::future<std::optional<LendRefusal>> refusal = StartToLend(stopSource.get_token());
    stopSource.request_stop();
    EXPECT_EQ(refusal.get(), LendRefusal::Stopped);
    EXPECT_EQ(GetStatus("SERIAL1"), CameraStatus::Connected);
}

TEST_F(CCameraRosterTest, shouldNotWaitForASetWithoutTheCamera)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    m_roster.Return("SERIAL3", START);

    // With a deadline that is over, each of them that had to wait would be `TimedOut`.
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), LendRefusal::Lost);
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL3", START, {})), std::nullopt);
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL4", START, {})), LendRefusal::NotChecked);
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", START, {})), LendRefusal::TimedOut);
}

TEST_F(CCameraRosterTest, shouldExpectTheImagesOfTheCamerasOfASetFromItsEnd)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3"});
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), std::nullopt);
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    m_roster.Return("SERIAL2", START + seconds{2});

    m_roster.EndSet(START + seconds{6});
    std::map<std::string, steady_clock::time_point> connectedAt;
    EXPECT_TRUE(m_roster.UseEachConnected([&connectedAt](CCheckedCamera& camera, int, steady_clock::time_point time) { connectedAt[camera.GetCamera().sSerialNumber] = time; }));
    EXPECT_THAT(connectedAt, ElementsAre(Pair("SERIAL1", START + seconds{6}), Pair("SERIAL2", START + seconds{2}), Pair("SERIAL3", START + seconds{6})));
}

TEST_F(CCameraRosterTest, shouldGiveAllCamerasAwayWithoutWaitingForASetThatNobodyUsesYet)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    ASSERT_TRUE(m_roster.Uncheck("SERIAL2"));

    // Hangs when it has to wait.
    std::vector<std::unique_ptr<CCheckedCamera>> cameras = m_roster.TakeAll();
    EXPECT_THAT(cameras, SizeIs(2));
    cameras.clear();
    EXPECT_FALSE(m_roster.UseSet([](std::span<CCheckedCamera* const>) { ADD_FAILURE(); }));
    m_roster.EndSet(START);
    EXPECT_FALSE(m_roster.BeginSet().has_value());
}

TEST_F(CCameraRosterTest, shouldGiveAllCamerasAwayOnlyAfterTheUserOfASetIsDone)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_TRUE(m_roster.BeginSet().has_value());
    std::future<std::vector<std::unique_ptr<CCheckedCamera>>> cameras;

    EXPECT_TRUE(m_roster.UseSet([&](std::span<CCheckedCamera* const> used) {
        cameras = std::async(std::launch::async, [this] { return m_roster.TakeAll(); });
        EXPECT_EQ(cameras.wait_for(A_MOMENT), std::future_status::timeout);
        for (CCheckedCamera* const pCamera : used)
        {
            EXPECT_EQ(pCamera->ReadLostCount(), 0);
        }
    }));
    EXPECT_THAT(cameras.get(), SizeIs(2));
    EXPECT_FALSE(m_roster.UseSet([](std::span<CCheckedCamera* const>) { ADD_FAILURE(); }));
}

TEST_F(CCameraRosterTest, shouldGiveAllCamerasAwayAtTheEnd)
{
    Connect({"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4"});
    m_roster.MarkLost("SERIAL2", START);
    ASSERT_EQ(TakeTask(), "Drop SERIAL2");
    m_roster.MarkLost("SERIAL3", START);
    ASSERT_TRUE(m_roster.Uncheck("SERIAL4"));
    ASSERT_TRUE(m_roster.Check("SERIAL5"));

    std::vector<std::unique_ptr<CCheckedCamera>> cameras = m_roster.TakeAll();
    std::vector<std::string> serialNumbers;
    for (const std::unique_ptr<CCheckedCamera>& pCamera : cameras)
    {
        serialNumbers.push_back(pCamera->GetCamera().sSerialNumber);
    }
    EXPECT_THAT(serialNumbers, UnorderedElementsAre("SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4"));
    EXPECT_EQ(m_roster.GetSelected(), std::nullopt);
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4", "SERIAL5"})
    {
        EXPECT_FALSE(m_roster.Use(sSerialNumber, [](CCheckedCamera&) { ADD_FAILURE(); }));
        EXPECT_EQ(GetStatus(sSerialNumber), CameraStatus::Found);
        EXPECT_FALSE(IsChecked(sSerialNumber));
    }
    EXPECT_TRUE(m_roster.UseEachConnected([](CCheckedCamera&, int, steady_clock::time_point) { ADD_FAILURE(); }));
    EXPECT_EQ(TakeTask(START + seconds{60}), "nothing");
    EXPECT_THAT(m_roster.TakeAll(), IsEmpty());

    cameras.clear();
    for (const std::string sSerialNumber : {"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL4"})
    {
        EXPECT_FALSE(m_connected.GetCamera(sSerialNumber).IsConnected());
    }
}

TEST_F(CCameraRosterTest, shouldTakeNoCameraAfterItGaveAllAway)
{
    Connect({"SERIAL1"});
    m_roster.MarkLost("SERIAL1", START);
    m_roster.TakeAll().clear();

    EXPECT_NE(m_roster.Admit(m_connected.Open("SERIAL2"), START), nullptr);
    EXPECT_EQ(m_roster.Readmit("SERIAL1", m_connected.GetCamera("SERIAL1").Open(seconds{5}, {}).value(), START), std::nullopt);
    EXPECT_FALSE(m_connected.GetCamera("SERIAL1").IsConnected());
    EXPECT_EQ(GetRefusal(m_roster.Lend("SERIAL1", steady_clock::now() + LONG_ENOUGH, {})), LendRefusal::NotChecked);
}

TEST_F(CCameraRosterTest, shouldGiveAllCamerasAwayOnlyWhenNobodyUsesThemAnyMore)
{
    Connect({"SERIAL1", "SERIAL2"});
    ASSERT_EQ(GetRefusal(m_roster.Lend("SERIAL2", START, {})), std::nullopt);
    std::future<std::vector<std::unique_ptr<CCheckedCamera>>> cameras;

    EXPECT_TRUE(m_roster.Use("SERIAL1", [&](CCheckedCamera& camera) {
        cameras = std::async(std::launch::async, [this] { return m_roster.TakeAll(); });
        EXPECT_EQ(cameras.wait_for(A_MOMENT), std::future_status::timeout);
        EXPECT_EQ(camera.ReadLostCount(), 0);
    }));
    EXPECT_EQ(cameras.wait_for(A_MOMENT), std::future_status::timeout);
    // A person checked the camera again just before the program ended.
    EXPECT_TRUE(m_roster.Check("SERIAL2"));
    m_roster.Return("SERIAL2", START);
    EXPECT_THAT(cameras.get(), SizeIs(2));
    EXPECT_EQ(GetStatus("SERIAL2"), CameraStatus::Connecting);
}

/** @brief The threads of the program, each of which does with the list what it does there, but much faster. */
class CBusyRosterTest : public CCameraRosterTest
{
protected:
    static constexpr int ROUNDS = 400;
    static constexpr std::array SERIAL_NUMBERS{"SERIAL1", "SERIAL2", "SERIAL3", "SERIAL6"};

    /** @brief Do something with a camera that no other thread may use meanwhile. */
    void Work(CCheckedCamera& camera)
    {
        std::atomic<int>& userCount = m_userCounts.at(camera.GetCamera().sSerialNumber);
        EXPECT_EQ(++userCount, 1);
        static_cast<void>(camera.ReadLostCount());
        std::this_thread::yield();
        --userCount;
    }

    /** @brief Capture the set that `RunCameraThread` has begun, if it has, as the thread that connects does. */
    void CaptureSet()
    {
        if (!m_bSetBegun.exchange(false))
        {
            return;
        }

        EXPECT_TRUE(m_roster.UseSet([this](std::span<CCheckedCamera* const> cameras) {
            for (CCheckedCamera* const pCamera : cameras)
            {
                Work(*pCamera);
            }
            ++m_setCount;
        }));
        m_roster.EndSet(START);
    }

    /** @brief Check and uncheck, select, change settings, look after the images and begin sets, as the thread of the cameras does. */
    void RunCameraThread()
    {
        for (int i = 0; i < ROUNDS; ++i)
        {
            // Nothing while the set of an earlier round is still being captured.
            if (m_roster.BeginSet())
            {
                m_bSetBegun = true;
            }
            const std::string sSerialNumber = SERIAL_NUMBERS.at(static_cast<size_t>(i) % SERIAL_NUMBERS.size());
            static_cast<void>(i % 9 == 0 ? m_roster.Uncheck(sSerialNumber) : m_roster.Check(sSerialNumber));
            m_roster.Select(sSerialNumber);
            m_roster.Use(sSerialNumber, [this](CCheckedCamera& camera) { Work(camera); });
            static_cast<void>(m_roster.UseEachConnected([this, i](CCheckedCamera& camera, int, steady_clock::time_point) {
                Work(camera);
                if (i % 7 == 0)
                {
                    m_roster.MarkLost(camera.GetCamera().sSerialNumber, START);
                }
            }));
        }
    }

    /** @brief Borrow cameras, as the inspection does. */
    void RunInspectionThread()
    {
        for (int i = 0; i < ROUNDS; ++i)
        {
            const std::string sSerialNumber = SERIAL_NUMBERS.at(static_cast<size_t>(i / 2) % SERIAL_NUMBERS.size());
            const std::expected<CCheckedCamera*, LendRefusal> lent = m_roster.Lend(sSerialNumber, steady_clock::now() + milliseconds{5}, {});
            if (lent)
            {
                Work(**lent);
                m_roster.Return(sSerialNumber, START);
            }
        }
    }

    std::map<std::string, std::atomic<int>> m_userCounts; // By serial number. The map does not change while the threads run.
    std::atomic<bool> m_bSetBegun = false;                // Until the other thread captures it.
    std::atomic<int> m_setCount = 0;
};

TEST_F(CBusyRosterTest, shouldKeepItsPromisesWhenAllThreadsUseItAtOnce)
{
    for (const std::string sSerialNumber : SERIAL_NUMBERS)
    {
        m_userCounts[sSerialNumber] = 0;
        Connect({sSerialNumber});
    }

    std::jthread searchThread{[this](const std::stop_token& stopToken) {
        while (!stopToken.stop_requested())
        {
            m_roster.ReplaceFound({});
            m_roster.ReplaceFound(CFakeCameraNetwork::GetSurvey());
            std::this_thread::sleep_for(milliseconds{1});
        }
    }};
    std::jthread linkThread{[this](const std::stop_token& stopToken) {
        for (steady_clock::time_point now = START; !stopToken.stop_requested(); now += CCameraRoster::RETRY_INTERVAL)
        {
            m_connected.Settle(now);
            CaptureSet();
            std::this_thread::yield();
        }
    }};
    std::jthread inspectionThread{[this] { RunInspectionThread(); }};
    RunCameraThread();
    inspectionThread.join();
    searchThread = {};
    linkThread = {};
    CaptureSet();
    EXPECT_GT(m_setCount, 0);

    // The last call of the observer tells how the cameras really are.
    for (const std::string sSerialNumber : SERIAL_NUMBERS)
    {
        EXPECT_EQ(m_roster.Use(sSerialNumber, [](CCheckedCamera&) {}), GetStatus(sSerialNumber) == CameraStatus::Connected) << sSerialNumber;
    }
    EXPECT_EQ(m_roster.GetSelected(), m_connected.GetRosterObserver().GetCalls().back().selectedSerialNumber);
    m_roster.TakeAll().clear();
    for (const std::string sSerialNumber : SERIAL_NUMBERS)
    {
        EXPECT_FALSE(m_connected.GetCamera(sSerialNumber).IsConnected()) << sSerialNumber;
    }
}
