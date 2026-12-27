#include "AllowedActions.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "Mode.h"

using testing::IsEmpty;

/** @brief States that allow a button. A field without a value stands for every value. */
struct ButtonCondition
{
    std::optional<Mode> mode = std::nullopt;
    std::optional<bool> cameraSdk = std::nullopt;
    std::optional<bool> inspecting = std::nullopt;
    std::optional<bool> searching = std::nullopt;
    std::optional<bool> cameraSelected = std::nullopt;
    std::optional<bool> reference = std::nullopt;
    std::optional<bool> anyImage = std::nullopt;
    std::optional<bool> anyInspected = std::nullopt;
};

static bool Matches(const ButtonCondition& condition, const ScreenState& state)
{
    return condition.mode.value_or(state.mode) == state.mode &&
           condition.cameraSdk.value_or(state.bCameraSdk) == state.bCameraSdk &&
           condition.inspecting.value_or(state.bInspecting) == state.bInspecting &&
           condition.searching.value_or(state.bSearching) == state.bSearching &&
           condition.cameraSelected.value_or(state.bCameraSelected) == state.bCameraSelected &&
           condition.reference.value_or(state.bReference) == state.bReference &&
           condition.anyImage.value_or(state.imageCount != 0) == (state.imageCount != 0) &&
           condition.anyInspected.value_or(state.inspectedCount != 0) == (state.inspectedCount != 0);
}

/** @brief Make every combination of the flags, each with an empty list and with lists inspected not at all, partly, and fully. */
static std::vector<ScreenState> MakeEveryState()
{
    struct ListSize
    {
        size_t imageCount = 0;
        size_t inspectedCount = 0;
    };
    constexpr unsigned int FLAG_COMBINATIONS = 1U << 6U;

    std::vector<ScreenState> states;
    for (unsigned int uFlags = 0; uFlags < FLAG_COMBINATIONS; ++uFlags)
    {
        for (const ListSize& list : {ListSize{0, 0}, ListSize{1, 0}, ListSize{2, 1}, ListSize{1, 1}})
        {
            states.push_back(ScreenState{.mode = (uFlags & 1U) != 0 ? Mode::Live : Mode::Dataset,
                                         .bCameraSdk = (uFlags & 2U) != 0,
                                         .bInspecting = (uFlags & 4U) != 0,
                                         .bSearching = (uFlags & 8U) != 0,
                                         .bCameraSelected = (uFlags & 16U) != 0,
                                         .bReference = (uFlags & 32U) != 0,
                                         .imageCount = list.imageCount,
                                         .inspectedCount = list.inspectedCount});
        }
    }

    return states;
}

static std::string Describe(const ScreenState& state)
{
    return std::format("{} sdk={} inspecting={} searching={} camera={} reference={} images={} inspected={}",
                       state.mode == Mode::Live ? "live" : "dataset", state.bCameraSdk, state.bInspecting, state.bSearching,
                       state.bCameraSelected, state.bReference, state.imageCount, state.inspectedCount);
}

/** @brief Find the states where the button is allowed outside all of the conditions, or not allowed within one of them. */
static std::vector<std::string> FindWrongStates(bool AllowedActions::* pButton, const std::vector<ButtonCondition>& conditions)
{
    std::vector<std::string> wrongStates;
    for (const ScreenState& state : MakeEveryState())
    {
        const bool bExpected = std::ranges::any_of(conditions, [&state](const ButtonCondition& condition) { return Matches(condition, state); });
        if (GetAllowedActions(state).*pButton != bExpected)
        {
            wrongStates.push_back(Describe(state));
        }
    }

    return wrongStates;
}

TEST(AllowedActionsTest, shouldChangeTheModeUnlessInspecting)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bChangeMode, {{.inspecting = false}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldEnterTheLiveModeOnlyWithTheCameraSdk)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bEnterLive, {{.cameraSdk = true, .inspecting = false}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldSelectAFolderOnlyInTheDatasetMode)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bSelectFolder, {{.mode = Mode::Dataset, .inspecting = false}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldSelectACameraOnlyInTheLiveModeAfterTheSearch)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bSelectCamera, {{.mode = Mode::Live, .inspecting = false, .searching = false}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldStartWithAnImageInTheDatasetModeOrWithACameraInTheLiveMode)
{
    const std::vector<ButtonCondition> conditions = {
        {.mode = Mode::Dataset, .inspecting = false, .anyImage = true},
        {.mode = Mode::Live, .inspecting = false, .searching = false, .cameraSelected = true},
    };

    EXPECT_THAT(FindWrongStates(&AllowedActions::bStart, conditions), IsEmpty());
}

TEST(AllowedActionsTest, shouldStopOnlyWhileInspecting)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bStop, {{.inspecting = true}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldChangeTheSettingsUnlessInspecting)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bChangeSettings, {{.inspecting = false}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldReinspectOnlyInspectedImagesWithAReference)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bReinspect, {{.inspecting = false, .reference = true, .anyInspected = true}}), IsEmpty());
}

TEST(AllowedActionsTest, shouldSaveTheResultsOnlyOfInspectedImages)
{
    EXPECT_THAT(FindWrongStates(&AllowedActions::bSaveResults, {{.inspecting = false, .anyInspected = true}}), IsEmpty());
}
