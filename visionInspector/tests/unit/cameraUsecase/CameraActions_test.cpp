#include "CameraActions.h"

#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "CameraStatus.h"

using testing::IsEmpty;

/** @brief States that allow a button. A field without a value stands for every value, no selected camera included. */
struct CameraButtonCondition
{
    std::optional<bool> searching = std::nullopt;
    std::optional<CameraStatus> selectedStatus = std::nullopt;
    std::optional<bool> balancing = std::nullopt;
};

static bool Matches(const CameraButtonCondition& condition, const CameraScreenState& state)
{
    return condition.searching.value_or(state.bSearching) == state.bSearching &&
           (!condition.selectedStatus || condition.selectedStatus == state.selectedStatus) &&
           condition.balancing.value_or(state.bBalancing) == state.bBalancing;
}

/** @brief A state with the text that names it when a test fails. */
struct NamedCameraState
{
    std::string sName;
    CameraScreenState state;
};

/** @brief Make every combination of the flags with every status of the selected camera, and with no selected camera. */
static std::vector<NamedCameraState> MakeEveryCameraState()
{
    struct Selection
    {
        std::string_view name;
        std::optional<CameraStatus> status;
    };
    static constexpr std::array<Selection, 7> SELECTIONS = {{{"none", std::nullopt},
                                                             {"found", CameraStatus::Found},
                                                             {"connecting", CameraStatus::Connecting},
                                                             {"connected", CameraStatus::Connected},
                                                             {"lost", CameraStatus::Lost},
                                                             {"in use", CameraStatus::InUse},
                                                             {"inspecting", CameraStatus::Inspecting}}};

    std::vector<NamedCameraState> states;
    for (const Selection& selection : SELECTIONS)
    {
        for (const bool bSearching : {false, true})
        {
            for (const bool bBalancing : {false, true})
            {
                states.push_back({.sName = std::format("selected={} searching={} balancing={}", selection.name, bSearching, bBalancing),
                                  .state = {.bSearching = bSearching, .selectedStatus = selection.status, .bBalancing = bBalancing}});
            }
        }
    }

    return states;
}

/** @brief Find the states where the button is allowed outside the condition, or not allowed within it. */
static std::vector<std::string> FindWrongStates(bool CameraActions::* pButton, const CameraButtonCondition& condition)
{
    std::vector<std::string> wrongStates;
    for (const NamedCameraState& named : MakeEveryCameraState())
    {
        if (GetCameraActions(named.state).*pButton != Matches(condition, named.state))
        {
            wrongStates.push_back(named.sName);
        }
    }

    return wrongStates;
}

TEST(CameraActionsTest, shouldFindCamerasUnlessSearching)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bFind, {.searching = false}), IsEmpty());
}

TEST(CameraActionsTest, shouldChangeTheSettingsOnlyOfAConnectedCamera)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bChangeSettings, {.selectedStatus = CameraStatus::Connected}), IsEmpty());
}

TEST(CameraActionsTest, shouldUsePresetsOnlyOfAConnectedCameraThatIsNotBalancing)
{
    EXPECT_THAT(FindWrongStates(&CameraActions::bUsePresets, {.selectedStatus = CameraStatus::Connected, .balancing = false}), IsEmpty());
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
