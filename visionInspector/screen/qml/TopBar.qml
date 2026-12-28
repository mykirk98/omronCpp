pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The mode, the image folder or the camera, and the buttons that start and stop an inspection and save its results.
Rectangle {
    id: root

    required property CameraViewModel cameras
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

    component CameraBox: ComboBox {
        id: cameraBox

        required property CameraViewModel cameras
        // The list of the names is as wide as the box.
        readonly property real widestName: Math.max(0, ...cameras.names.map(name => metrics.advanceWidth(name)))

        currentIndex: cameras.selectedIndex
        font.pixelSize: Theme.text
        implicitHeight: 32
        implicitWidth: Math.ceil(widestName) + leftPadding + rightPadding
        leftPadding: 9
        model: cameras.names
        opacity: enabled ? 1 : 0.45
        rightPadding: 32

        background: Rectangle {
            border.color: cameraBox.visualFocus ? Theme.accent : Theme.controlLine
            border.width: cameraBox.visualFocus ? 2 : 1
            color: Theme.panel
            radius: 7
        }
        contentItem: Text {
            color: Theme.ink
            elide: Text.ElideMiddle
            font: cameraBox.font
            text: cameraBox.displayText
            textFormat: Text.PlainText
            verticalAlignment: Text.AlignVCenter
        }
        delegate: ItemDelegate {
            id: camera

            required property int index
            required property string modelData

            highlighted: cameraBox.highlightedIndex === index
            horizontalPadding: cameraBox.leftPadding
            objectName: "camera"
            width: ListView.view.width

            contentItem: Text {
                color: Theme.ink
                font: cameraBox.font
                text: camera.modelData
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }

        // A dark theme of the computer must not change the list either.
        palette {
            dark: Theme.muted
            light: Theme.faintLine
            mid: Theme.controlLine
            midlight: Theme.faintLine
            window: Theme.panel
        }

        onActivated: index => cameras.Select(index)
        // The box selects the first of new names by itself.
        onModelChanged: currentIndex = Qt.binding(() => cameras.selectedIndex)

        FontMetrics {
            id: metrics

            font: cameraBox.font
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

        Label {
            Layout.leftMargin: 6
            text: "카메라"
            visible: root.inspector.liveMode
        }

        Rectangle {
            border.color: Theme.line
            color: Theme.panel
            implicitHeight: 28
            implicitWidth: noCamera.width + 18
            radius: 6
            visible: root.inspector.liveMode && root.cameras.names.length === 0

            Text {
                id: noCamera

                anchors.centerIn: parent
                color: Theme.faint
                font.pixelSize: Theme.smallText
                text: root.cameras.searching ? "카메라를 찾는 중" : "찾은 카메라 없음"
            }
        }

        CameraBox {
            Layout.fillWidth: true
            Layout.maximumWidth: Layout.preferredWidth
            Layout.preferredWidth: Math.min(300, implicitWidth)
            cameras: root.cameras
            enabled: root.inspector.canSelectCamera
            objectName: "cameraBox"
            visible: root.inspector.liveMode && root.cameras.names.length > 0
        }

        ActionButton {
            enabled: root.inspector.canSelectCamera
            objectName: "findButton"
            text: "다시 찾기"
            visible: root.inspector.liveMode

            onClicked: root.cameras.Find()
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
            id: lightBox

            readonly property bool live: root.inspector.liveMode
            readonly property bool on: live && root.inspector.lightOn

            Layout.leftMargin: 6
            ToolTip.delay: 500
            ToolTip.text: live ? "가상 조명은 장비로 아무것도 보내지 않고, 받은 요청을 기록합니다" : "데이터셋 모드에서는 조명을 쓰지 않습니다"
            ToolTip.visible: hover.hovered
            border.color: Theme.line
            color: Theme.panel
            implicitHeight: 32
            implicitWidth: light.width + 24
            objectName: "light"
            radius: 16

            HoverHandler {
                id: hover
            }

            Row {
                id: light

                anchors.centerIn: parent
                spacing: 7

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    color: lightBox.on ? "#f5b301" : "#c3c8d0"
                    height: 10
                    radius: 5
                    width: 10

                    // The shine around the dot.
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -3
                        border.color: "#47f5b301"
                        border.width: 3
                        color: "transparent"
                        radius: 8
                        visible: lightBox.on
                    }
                }

                Label {
                    text: lightBox.live ? "가상 조명" : "조명"
                }

                Label {
                    color: Theme.ink
                    text: !lightBox.live ? "쓰지 않음" : lightBox.on ? "켜짐" : "꺼짐"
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
