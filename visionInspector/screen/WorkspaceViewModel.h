#pragma once

#include <optional>

#include <QObject>
#include <QtQml/qqmlregistration.h>

#include "Workspace.h"

class CCameraViewModel;
class CJobThread;
class CSettingsKeeper;

/**
 * @brief The workspace that the window shows, which a person changes at the top of the window. It is the inspection until something else is known.
 */
class CWorkspaceViewModel final : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(WorkspaceViewModel)
    QML_UNCREATABLE("WorkspaceViewModel is made in C++")
    Q_PROPERTY(bool camera READ IsCamera NOTIFY Changed)
    Q_PROPERTY(bool cameraAvailable READ IsCameraAvailable CONSTANT)

public:
    /**
     * @param jobThread Saves the workspace that a person chooses; must outlive this object.
     * @param settings Gets that workspace, on the job thread; must outlive those jobs.
     * @param cameras Searches for the cameras when their workspace opens for the first time; must outlive this object.
     * @param bCameraAvailable Whether the program has a camera workspace, which needs the camera SDK.
     */
    CWorkspaceViewModel(CJobThread& jobThread, CSettingsKeeper& settings, CCameraViewModel& cameras, bool bCameraAvailable);

    /**
     * @brief Show the workspace that the program starts with, or the inspection if the program does not have it, unless a person has chosen one meanwhile.
     * @param workspace Workspace from `StartupOutcome`.
     */
    void ShowAtStart(Workspace workspace);

    /**
     * @brief Show a workspace if the program has it, and remember it for the next start as soon as the running job has ended.
     * @param bCamera Whether it is the camera workspace.
     */
    Q_INVOKABLE void Show(bool bCamera);

    /**
     * @brief Tell whether the window shows the camera workspace.
     */
    [[nodiscard]] bool IsCamera() const noexcept;

    /**
     * @brief Tell whether the program has a camera workspace.
     */
    [[nodiscard]] bool IsCameraAvailable() const noexcept;

signals:
    /**
     * @brief Tell that the window shows another workspace.
     */
    void Changed();

private:
    /** @brief Tell whether the program has a workspace. */
    [[nodiscard]] bool Has(Workspace workspace) const noexcept;

    /** @brief Put a workspace on the screen. */
    void ChangeTo(Workspace workspace);

    CJobThread& m_jobThread;
    CSettingsKeeper& m_settings; ///< Only for the job thread
    CCameraViewModel& m_cameras;
    const bool m_bCameraAvailable;
    std::optional<Workspace> m_workspace; ///< Nothing until it was loaded or a person chose one
};
