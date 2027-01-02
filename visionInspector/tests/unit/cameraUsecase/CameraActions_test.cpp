#include "CameraActions.h"

#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraStatus.h"

using testing::IsEmpty;

/** @brief States that allow a button. A field without a value stands for every value, no selected camera included. */
struct CameraButtonCondition
{
    std::optional<bool> searching = std::nullopt;
    std::optional<bool> capturing = std::nullopt;
    std::optional<CameraStatus> selectedStatus = std::nullopt;
    std::optional<bool> anyConnected = std::nullopt;
    std::optional<bool> anyConnecting = std::nullopt;
    std::optional<bool> balancing = std::nullopt;
};

static bool Matches(const CameraButtonCondition& condition, const CameraScreenState& state)
{
    return condition.searching.value_or(state.bSearching) == state.bSearching &&
           condition.capturing.value_or(state.bCapturingSet) == state.bCapturingSet &&
           (!condition.selectedStatus || condition.selectedStatus == state.selectedStatus) &&
           condition.anyConnected.value_or(state.connectedCount > 0) == (state.connectedCount > 0) &&
           condition.anyConnecting.value_or(state.connectingCount > 0) == (state.connectingCount > 0) &&
           condition.balancing.value_or(state.bBalancing) == state.bBalancing;
}

/** @brief Name a state when a test fails. */
static std::string Describe(const CameraScreenState& state)
{
    const std::string sSelected = state.selectedStatus ? std::to_string(std::to_underlying(*state.selectedStatus)) : "none";
    return std::format("searching={} capturing={} selected={} connected={} connecting={} balancing={}", state.bSearching, state.bCapturingSet, sSelected, state.connectedCount, state.connectingCount, state.bBalancing);
}

/** @brief Make a copy of each state with each of these values in a field. */
template <typename Value>
static std::vector<CameraScreenState> Vary(const std::vector<CameraScreenState>& states, Value CameraScreenState::* pField, std::initializer_list<std::type_identity_t<Value>> values)
{
    std::vector<CameraScreenState> varied;
    for (CameraScreenState state : states)
    {
        for (const Value& value : values)
        {
            state.*pField = value;
            varied.push_back(state);
        }
    }

    return varied;
}

/** @brief Make every combination of the flags and of no, one or more cameras with every status of the selected camera, and with no selected camera. */
static std::vector<CameraScreenState> MakeEveryCameraState()
{
    std::vector<CameraScreenState> states{CameraScreenState{}};
    states = Vary(states, &CameraScreenState::bSearching, {false, true});
    states = Vary(states, &CameraScreenState::bCapturingSet, {false, true});
    states = Vary(states, &CameraScreenState::selectedStatus, {std::nullopt, CameraStatus::Found, CameraStatus::Connecting, CameraStatus::Connected, CameraStatus::Lost, CameraStatus::InUse, CameraStatus::Inspecting});
    states = Vary(states, &CameraScreenState::connectedCount, {0, 1, 4});
    states = Vary(states, &CameraScreenState::connectingCount, {0, 1, 4});
    states = Vary(states, &CameraScreenState::bBalancing, {false, true});
    return states;
}

/** @brief Find the states where the button is allowed outside the condition, or not allowed within it. */
static std::vector<std::string> FindWrongStates(bool CameraActions::* pButton, const CameraButtonCondition& condition)
{
    std::vector<std::string> wrongStates;
    for (const CameraScreenState& state : MakeEveryCameraState())
    {
        if (GetCameraActions(state).*pButton != Matches(condition, state))
        {
            wrongStates.push_back(Describe(state));
        }
    }

    return wrongStates;
}

TEST(CameraActionsTest, shouldFindCamerasUnlessSearching)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bFind, {.searching = false}), IsEmpty());
}

TEST(CameraActionsTest, shouldChangeTheSettingsOnlyOfAConnectedCameraAndNotDuringASet)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bChangeSettings, {.capturing = false, .selectedStatus = CameraStatus::Connected}), IsEmpty());
}

TEST(CameraActionsTest, shouldUsePresetsOnlyOfAConnectedCameraThatIsNotBalancingAndNotDuringASet)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bUsePresets, {.capturing = false, .selectedStatus = CameraStatus::Connected, .balancing = false}), IsEmpty());
}

TEST(CameraActionsTest, shouldCaptureASetOnlyWithAConnectedCameraWhileNoneIsBeingConnectedAndNotDuringAnotherSet)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bCaptureSet, {.capturing = false, .anyConnected = true, .anyConnecting = false}), IsEmpty());
}

TEST(CanCheckTest, shouldCheckACameraUnlessSomethingElseUsesIt)
{
    EXPECT_TRUE(CanCheck(CameraStatus::Found, false));
    EXPECT_TRUE(CanCheck(CameraStatus::Connecting, false));
    EXPECT_TRUE(CanCheck(CameraStatus::Connected, false));
    EXPECT_TRUE(CanCheck(CameraStatus::Lost, false));
    EXPECT_FALSE(CanCheck(CameraStatus::InUse, false));
    EXPECT_FALSE(CanCheck(CameraStatus::Inspecting, false));
}

TEST(CanCheckTest, shouldCheckNoCameraWhileSearching)
{
    EXPECT_FALSE(CanCheck(CameraStatus::Found, true));
    EXPECT_FALSE(CanCheck(CameraStatus::Connecting, true));
    EXPECT_FALSE(CanCheck(CameraStatus::Connected, true));
    EXPECT_FALSE(CanCheck(CameraStatus::Lost, true));
    EXPECT_FALSE(CanCheck(CameraStatus::InUse, true));
    EXPECT_FALSE(CanCheck(CameraStatus::Inspecting, true));
}
