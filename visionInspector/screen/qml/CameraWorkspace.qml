pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// The workspace for watching the cameras and adjusting them: everything a person sees and does there, and the window that opens over it.
Item {
    id: root

    required property CameraDeskViewModel cameraDesk
    required property CameraViewModel cameras
    // Room at the beginning of the tool bar for the buttons that change the workspace.
    required property real switchWidth
    // The middle shows the images of a set, else that there is no camera, else the videos. The images are files, so a person can look at them without any camera.
    readonly property bool setShown: cameraDesk.sets.viewedIndex >= 0
    // Nobody knows during a search. Every video is of a camera in the list.
    readonly property bool noCameraShown: !setShown && cards.count === 0 && cameraDesk.canFind
    // Whether the window is open that belongs to this workspace.
    readonly property bool windowOpen: presetPanel.windowOpen

    CameraToolBar {
        id: toolBar

        cameraDesk: root.cameraDesk
        cameras: root.cameras
        objectName: "cameraToolBar"
        switchWidth: root.switchWidth
        width: parent.width
    }

    NoticeBar {
        id: noticeBar

        anchors.top: toolBar.bottom
        buttonText: root.cameraDesk.notice.buttonText
        error: root.cameraDesk.notice.error
        objectName: "noticeBar"
        shown: root.cameraDesk.notice.visible
        text: root.cameraDesk.notice.text
        width: parent.width

        onActionRequested: root.cameraDesk.notice.InvokeAction()
    }

    CameraList {
        id: cameraList

        anchors {
            bottom: setStrip.top
            left: parent.left
            top: noticeBar.bottom
        }
        cameraDesk: root.cameraDesk
    }

    VideoGrid {
        id: videoGrid

        anchors {
            bottom: setStrip.top
            left: cameraList.right
            right: side.left
            top: noticeBar.bottom
        }
        cameraDesk: root.cameraDesk
        // An item that is not visible would keep the focus and get the keys.
        enabled: visible
        visible: !root.setShown && !root.noCameraShown
    }

    SetView {
        anchors.fill: videoGrid
        sets: root.cameraDesk.sets
        visible: root.setShown
    }

    Rectangle {
        id: noCamera

        anchors.fill: videoGrid
        color: Theme.view
        enabled: visible
        objectName: "noCamera"
        visible: root.noCameraShown

        Column {
            anchors.centerIn: parent
            spacing: 5

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                color: Theme.viewTitle
                font.bold: true
                font.pixelSize: 15
                text: "카메라를 찾지 못했습니다"
            }

            Text {
                color: Theme.viewText
                font.pixelSize: Theme.text
                horizontalAlignment: Text.AlignHCenter
                lineHeight: 24
                lineHeightMode: Text.FixedHeight
                text: "케이블과 전원을 확인한 뒤 다시 찾아 주세요.\n검사 작업 공간의 데이터셋 모드는 그대로 쓸 수 있습니다."
                topPadding: 16
            }

            ActionButton {
                anchors.horizontalCenter: parent.horizontalCenter
                objectName: "findAgainButton"
                text: "다시 찾기"

                onClicked: root.cameras.Find()
            }
        }
    }

    // The boxes scroll when they are too high for the window.
    Flickable {
        id: side

        ScrollBar.vertical: ScrollBar {
            policy: side.interactive ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            // In the middle between the boxes and the edge of the window.
            rightPadding: 1
        }

        anchors {
            bottom: setStrip.top
            right: parent.right
            top: noticeBar.bottom
        }
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        contentHeight: boxes.height + 2 * boxes.y
        interactive: contentHeight > height
        objectName: "side"
        width: 300

        Column {
            id: boxes

            spacing: 8
            width: 283
            x: 9
            y: 8

            Repeater {
                id: cards

                model: root.cameraDesk.list

                // The name of the selected camera and what the list tells about it. It is hidden while the camera has no values to show, as the boxes below are.
                Rectangle {
                    id: card

                    required property string detailText
                    required property string name
                    required property string serial

                    border.color: Theme.line
                    color: Theme.panel
                    height: detail.y + detail.height + 9
                    objectName: "cameraCard"
                    radius: 8
                    visible: serial === root.cameraDesk.selectedSerial && root.cameraDesk.settings.kind === "values"
                    width: boxes.width

                    Text {
                        id: title

                        color: Theme.ink
                        font.bold: true
                        font.family: Theme.fixedWidthFont
                        font.pixelSize: 15
                        text: card.name
                        textFormat: Text.PlainText
                        width: parent.width - 26
                        wrapMode: Text.Wrap
                        x: 13
                        y: 8
                    }

                    Text {
                        id: detail

                        anchors.top: title.bottom
                        anchors.topMargin: 3
                        color: Theme.muted
                        font.pixelSize: Theme.text
                        text: card.detailText
                        textFormat: Text.PlainText
                        width: title.width
                        wrapMode: Text.Wrap
                        x: 13
                    }
                }
            }

            CameraSettingsPanel {
                settings: root.cameraDesk.settings
                width: parent.width
            }

            BrightnessPanel {
                settings: root.cameraDesk.settings
                width: parent.width
            }

            PresetPanel {
                id: presetPanel

                settings: root.cameraDesk.settings
                width: parent.width
            }
        }
    }

    Rectangle {
        anchors {
            bottom: side.bottom
            left: side.left
            top: side.top
        }
        color: Theme.line
        width: 1
    }

    SetStrip {
        id: setStrip

        anchors.bottom: statusLine.top
        sets: root.cameraDesk.sets
        width: parent.width
    }

    CameraStatusLine {
        id: statusLine

        anchors.bottom: parent.bottom
        cameraDesk: root.cameraDesk
        objectName: "cameraStatus"
        width: parent.width
    }
}
