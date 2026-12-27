#include "AllowedActions.h"

#include "Mode.h"

AllowedActions GetAllowedActions(const ScreenState& state) noexcept
{
    if (state.bInspecting)
    {
        return {.bStop = true};
    }

    const bool bLive = state.mode == Mode::Live;
    // A search goes on after a change to the dataset mode, where it holds nothing up.
    const bool bCameraReady = state.bCameraSelected && !state.bSearching;
    const bool bAnyInspected = state.inspectedCount > 0;

    return {
        .bChangeMode = true,
        .bEnterLive = state.bCameraSdk,
        .bSelectFolder = !bLive,
        .bSelectCamera = bLive && !state.bSearching,
        .bStart = bLive ? bCameraReady : state.imageCount > 0,
        .bStop = false,
        .bChangeSettings = true,
        .bReinspect = state.bReference && bAnyInspected,
        .bSaveResults = bAnyInspected,
    };
}
