import QtQuick
import QtQuick.Controls.Basic

// How strictly the next inspection judges, and the button for judging the inspected images again.
Card {
    id: root

    required property InspectorViewModel inspector

    title: "민감도"

    Item {
        height: 22
        width: parent.width

        Text {
            id: low

            anchors.verticalCenter: parent.verticalCenter
            color: Theme.muted
            font.pixelSize: Theme.smallText
            text: "낮음"
        }

        Slider {
            id: slider

            anchors {
                left: low.right
                leftMargin: 8
                right: high.left
                rightMargin: 8
                verticalCenter: parent.verticalCenter
            }
            enabled: root.inspector.canChangeSettings
            from: root.inspector.lowestSensitivity
            implicitHeight: 22
            objectName: "sensitivitySlider"
            opacity: enabled ? 1 : 0.45
            padding: 0
            snapMode: Slider.SnapAlways
            stepSize: 1
            to: root.inspector.highestSensitivity
            value: root.inspector.sensitivity

            background: Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                border.color: Theme.controlLine
                color: Theme.faintLine
                height: 8
                radius: 4
                width: slider.width

                Rectangle {
                    color: Theme.accent
                    height: parent.height
                    radius: 4
                    width: slider.handle.x + slider.handle.width / 2
                }
            }
            handle: Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                border.color: slider.visualFocus ? Theme.ink : Theme.accent
                color: Theme.accent
                height: 16
                radius: 8
                width: 16
                x: slider.visualPosition * (slider.width - width)
            }

            onMoved: root.inspector.SetSensitivity(value)
        }

        Text {
            id: high

            anchors {
                right: level.left
                verticalCenter: parent.verticalCenter
            }
            color: Theme.muted
            font.pixelSize: Theme.smallText
            text: "높음"
        }

        Text {
            id: level

            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            color: Theme.ink
            font.bold: true
            font.pixelSize: Theme.text
            horizontalAlignment: Text.AlignRight
            objectName: "level"
            text: root.inspector.sensitivity
            width: 30
        }
    }

    Text {
        bottomPadding: 6
        color: Theme.muted
        font.pixelSize: Theme.smallText
        text: "높을수록 작은 차이도 불량으로 봅니다."
        topPadding: 2
    }

    ActionButton {
        enabled: root.inspector.canReinspect
        objectName: "reinspectButton"
        text: "다시 검사"
        width: parent.width

        onClicked: root.inspector.Reinspect()
    }
}
