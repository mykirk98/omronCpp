pragma ComponentBehavior: Bound

import QtQuick

// The window of the program. A person who closes it ends the program, which can take until the running work has ended.
Window {
    id: root

    // A program without the camera SDK has none.
    property CameraDeskViewModel cameraDesk: null
    required property CameraViewModel cameras
    required property InspectorViewModel inspector
    required property NoticeViewModel notice
    required property ReferenceViewModel reference
    required property SelectionViewModel selection
    required property WorkspaceViewModel workspace

    // This signal begins with a capital letter, for which QML has no handlers.
    Component.onCompleted: inspector.ReadyToQuit.connect(close)
    // Quitting by the menu or the keyboard asks here too.
    onClosing: event => {
        event.accepted = inspector.RequestClose();
    }

    color: Theme.panel
    height: 800
    // Together with a title bar this is still less than 800.
    minimumHeight: 760
    minimumWidth: 1280
    title: "VisionInspector"
    visible: true
    width: 1320

    InspectWorkspace {
        id: inspectWorkspace

        anchors.fill: parent
        cameras: root.cameras
        // An item that is not visible would keep the focus and get the keys.
        enabled: !root.workspace.camera
        inspector: root.inspector
        notice: root.notice
        reference: root.reference
        selection: root.selection
        switchWidth: workspaceSwitch.width
        visible: !root.workspace.camera
    }

    Loader {
        id: cameraWorkspace

        active: root.cameraDesk !== null
        anchors.fill: parent
        enabled: root.workspace.camera
        visible: root.workspace.camera

        sourceComponent: CameraWorkspace {
            cameraDesk: root.cameraDesk
            cameras: root.cameras
            objectName: "cameraWorkspace"
            switchWidth: workspaceSwitch.width
        }
    }

    // In front of the tool bar of the workspace.
    WorkspaceSwitch {
        id: workspaceSwitch

        cameraNotice: root.cameraDesk?.notice.visible ?? false
        enabled: !inspectWorkspace.windowOpen && !(cameraWorkspace.item as CameraWorkspace)?.windowOpen
        inspectNotice: root.notice.visible
        objectName: "workspaceSwitch"
        workspace: root.workspace
    }
}
