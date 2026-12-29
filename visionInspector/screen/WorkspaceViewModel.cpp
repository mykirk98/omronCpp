#include "WorkspaceViewModel.h"

#include <stop_token>

#include <QObject>

#include "CameraViewModel.h"
#include "JobThread.h"
#include "SettingsKeeper.h"
#include "Workspace.h"

CWorkspaceViewModel::CWorkspaceViewModel(CJobThread& jobThread, CSettingsKeeper& settings, CCameraViewModel& cameras, bool bCameraAvailable)
    : m_jobThread{jobThread},
      m_settings{settings},
      m_cameras{cameras},
      m_bCameraAvailable{bCameraAvailable}
{
}

void CWorkspaceViewModel::ShowAtStart(Workspace workspace)
{
    if (!m_workspace)
    {
        ChangeTo(Has(workspace) ? workspace : Workspace::Inspect);
    }
}

void CWorkspaceViewModel::Show(bool bCamera)
{
    const Workspace workspace = bCamera ? Workspace::Camera : Workspace::Inspect;
    if (!Has(workspace) || workspace == m_workspace)
    {
        return;
    }

    // Nobody is told when a setting cannot be saved. The job thread logs an error that nobody expected.
    m_jobThread.Post([&settings = m_settings, workspace](const std::stop_token&) { settings.SetWorkspace(workspace); }, [] {});
    ChangeTo(workspace);
}

bool CWorkspaceViewModel::IsCamera() const noexcept
{
    return m_workspace == Workspace::Camera;
}

bool CWorkspaceViewModel::IsCameraAvailable() const noexcept
{
    return m_bCameraAvailable;
}

bool CWorkspaceViewModel::Has(Workspace workspace) const noexcept
{
    return workspace == Workspace::Inspect || m_bCameraAvailable;
}

void CWorkspaceViewModel::ChangeTo(Workspace workspace)
{
    m_workspace = workspace;
    emit Changed();

    if (IsCamera())
    {
        m_cameras.FindOnce();
    }
}
