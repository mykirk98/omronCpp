#include "CameraActions.h"

#include "CameraStatus.h"

CameraActions GetCameraActions(const CameraScreenState& state) noexcept
{
    const bool bConnected = state.selectedStatus == CameraStatus::Connected;

    return {
        .bFind = !state.bSearching,
        .bChangeSettings = bConnected,
        .bUsePresets = bConnected && !state.bBalancing,
    };
}

bool CanCheck(CameraStatus status, bool bSearching) noexcept
{
    return !bSearching && status != CameraStatus::InUse && status != CameraStatus::Inspecting;
}
