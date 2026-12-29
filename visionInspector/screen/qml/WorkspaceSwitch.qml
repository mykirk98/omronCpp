import QtQuick
import QtQuick.Layouts

// The buttons that change the workspace. They are at the beginning of the tool bar of every workspace, which leaves them as much room as they are wide.
RowLayout {
    id: root

    // Whether a workspace has a notice. A person is told only about the workspace that is not on the screen.
    required property bool cameraNotice
    required property bool inspectNotice
    required property WorkspaceViewModel workspace

    height: 50
    spacing: 8

    component WorkspaceButton: ChoiceButton {
        id: workspaceButton

        required property bool notice

        font.bold: true
        horizontalPadding: 16

        Rectangle {
            anchors {
                right: parent.right
                rightMargin: 5
                top: parent.top
                topMargin: 5
            }
            color: Theme.ng
            height: 7
            objectName: "noticeDot"
            radius: 3.5
            visible: workspaceButton.notice && !workspaceButton.selected
            width: 7
        }
    }

    Rectangle {
        Layout.leftMargin: 12
        border.color: Theme.controlLine
        color: Theme.panel
        implicitHeight: 32
        implicitWidth: workspaces.width + 2
        radius: 7

        Row {
            id: workspaces

            x: 1
            y: 1

            WorkspaceButton {
                enabled: root.workspace.cameraAvailable
                leftRadius: 6
                notice: root.cameraNotice
                objectName: "cameraWorkspaceButton"
                selected: root.workspace.camera
                text: "카메라"

                onClicked: root.workspace.Show(true)
            }

            Rectangle {
                color: Theme.controlLine
                height: 30
                width: 1
            }

            WorkspaceButton {
                notice: root.inspectNotice
                objectName: "inspectWorkspaceButton"
                rightRadius: 6
                selected: !root.workspace.camera
                text: "검사"

                onClicked: root.workspace.Show(false)
            }
        }
    }

    Text {
        color: Theme.muted
        font.pixelSize: Theme.smallText
        text: "카메라 SDK가 없습니다"
        visible: !root.workspace.cameraAvailable
    }

    Rectangle {
        Layout.leftMargin: 6
        Layout.rightMargin: 14
        color: Theme.line
        implicitHeight: 24
        implicitWidth: 1
    }
}
