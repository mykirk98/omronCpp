#include "CameraActions.h"

#include "CameraStatus.h"

CameraActions GetCameraActions(const CameraScreenState& state) noexcept
{
    const bool bChangeSettings = state.selectedStatus == CameraStatus::Connected && !state.bCapturingSet;

    return {
        .bFind = !state.bSearching,
        .bChangeSettings = bChangeSettings,
        .bUsePresets = bChangeSettings && !state.bBalancing,
        .bCaptureSet = state.connectedCount > 0 && state.connectingCount == 0 && !state.bCapturingSet,
    };
}

bool CanCheck(CameraStatus status, bool bSearching) noexcept
{
    return !bSearching && status != CameraStatus::InUse && status != CameraStatus::Inspecting;
}
