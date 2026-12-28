import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The mode, the image folder, and the buttons that start and stop an inspection and save its results.
Rectangle {
    id: root

    required property InspectorViewModel inspector

    signal folderRequested

    color: "#f4f5f7"
    implicitHeight: 50

    component Label: Text {
        color: Theme.muted
        font.pixelSize: Theme.text
    }

    component ModeButton: Button {
        id: modeButton

        property int leftRadius: 0
        property int rightRadius: 0
        required property bool selected

        font.pixelSize: Theme.text
        horizontalPadding: 13
        implicitHeight: 30
        opacity: enabled ? 1 : 0.45

        background: Rectangle {
            border.color: Theme.accent
            border.width: modeButton.visualFocus ? 2 : 0
            bottomLeftRadius: modeButton.leftRadius
            bottomRightRadius: modeButton.rightRadius
            color: modeButton.selected ? Theme.ink : Theme.panel
            topLeftRadius: modeButton.leftRadius
            topRightRadius: modeButton.rightRadius
        }
        contentItem: Text {
            color: modeButton.selected ? "white" : Theme.ink
            font: modeButton.font
            text: modeButton.text
            verticalAlignment: Text.AlignVCenter
        }
    }

    RowLayout {
        anchors {
            fill: parent
            leftMargin: 12
            rightMargin: 12
        }
        spacing: 8

        Label {
            text: "모드"
        }

        Rectangle {
            border.color: Theme.controlLine
            color: Theme.panel
            implicitHeight: 32
            implicitWidth: modes.width + 2
            radius: 7

            Row {
                id: modes

                x: 1
                y: 1

                ModeButton {
                    enabled: root.inspector.canChangeMode
                    leftRadius: 6
                    objectName: "datasetButton"
                    selected: !root.inspector.liveMode
                    text: "데이터셋"

                    onClicked: root.inspector.SetLiveMode(false)
                }

                Rectangle {
                    color: Theme.controlLine
                    height: 30
                    width: 1
                }

                ModeButton {
                    enabled: root.inspector.canEnterLive
                    objectName: "liveButton"
                    rightRadius: 6
                    selected: root.inspector.liveMode
                    text: "실시간 캡처"

                    onClicked: root.inspector.SetLiveMode(true)
                }
            }
        }

        Label {
            font.pixelSize: Theme.smallText
            text: "카메라 SDK가 없습니다"
            visible: !root.inspector.cameraSdkAvailable
        }

        Label {
            Layout.leftMargin: 6
            text: "이미지 폴더"
            visible: !root.inspector.liveMode
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.maximumWidth: Layout.preferredWidth
            Layout.preferredWidth: Math.min(300, Math.ceil(path.implicitWidth) + 18)
            border.color: Theme.line
            color: Theme.panel
            implicitHeight: 28
            radius: 6
            visible: !root.inspector.liveMode

            Text {
                id: path

                readonly property bool empty: root.inspector.datasetFolder === ""

                anchors {
                    fill: parent
                    leftMargin: 9
                    rightMargin: 9
                }
                color: empty ? Theme.faint : Theme.ink
                elide: Text.ElideMiddle
                font.family: empty ? Application.font.family : Theme.fixedWidthFont
                font.pixelSize: Theme.smallText
                objectName: "path"
                text: empty ? "고르지 않음" : root.inspector.datasetFolder
                textFormat: Text.PlainText
                verticalAlignment: Text.AlignVCenter
            }
        }

        ActionButton {
            enabled: root.inspector.canSelectFolder
            objectName: "folderButton"
            text: "폴더 선택"
            visible: !root.inspector.liveMode

            onClicked: root.folderRequested()
        }

        ActionButton {
            Layout.leftMargin: 6
            enabled: root.inspector.canStart
            highlighted: true
            objectName: "startButton"
            text: "시작"

            onClicked: root.inspector.Start()
        }

        ActionButton {
            Layout.leftMargin: 6
            enabled: root.inspector.canStop
            objectName: "stopButton"
            text: "정지"

            onClicked: root.inspector.Stop()
        }

        Item {
            Layout.fillWidth: true
        }

        ActionButton {
            enabled: root.inspector.canSaveResults
            objectName: "saveButton"
            text: "결과 저장"

            onClicked: root.inspector.SaveResults()
        }

        // The dataset mode uses no light, and this says so.
        Rectangle {
            Layout.leftMargin: 6
            ToolTip.delay: 500
            ToolTip.text: "데이터셋 모드에서는 조명을 쓰지 않습니다"
            ToolTip.visible: hover.hovered
            border.color: Theme.line
            color: Theme.panel
            implicitHeight: 32
            implicitWidth: light.width + 24
            objectName: "light"
            radius: 16
            visible: !root.inspector.liveMode

            HoverHandler {
                id: hover
            }

            Row {
                id: light

                anchors.centerIn: parent
                spacing: 7

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    color: "#c3c8d0"
                    height: 10
                    radius: 5
                    width: 10
                }

                Label {
                    text: "조명"
                }

                Label {
                    color: Theme.ink
                    text: "쓰지 않음"
                }
            }
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        color: Theme.line
        height: 1
        width: parent.width
    }
}
