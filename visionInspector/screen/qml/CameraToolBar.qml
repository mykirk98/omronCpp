import QtQuick
import QtQuick.Layouts

// The button that searches for the cameras, how many of them are connected, how much each port of the computer carries, and the button that captures a set.
Rectangle {
    id: root

    required property CameraDeskViewModel cameraDesk
    required property CameraViewModel cameras
    // Room at the beginning for the buttons that change the workspace.
    required property real switchWidth

    color: Theme.chrome
    implicitHeight: 50

    component Label: Text {
        color: Theme.muted
        // Digits of the same width, so that a changing number does not make the text jump.
        font.features: ({
                "tnum": 1
            })
        font.pixelSize: Theme.text
    }

    // One of the `portLoads` of `CameraDeskViewModel`. The bar is for the share of the speed of the link, which is not known for every port.
    component PortMeter: Row {
        id: portMeter

        required property var modelData

        spacing: 8

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.barBackground
            height: 8
            objectName: "loadBar"
            radius: 4
            visible: portMeter.modelData.limited
            width: 64

            Rectangle {
                color: portMeter.modelData.high ? "#d98a00" : Theme.accent
                height: parent.height
                objectName: "load"
                radius: 4
                width: parent.width * portMeter.modelData.share
            }
        }

        Label {
            text: portMeter.modelData.text
        }
    }

    RowLayout {
        anchors {
            fill: parent
            leftMargin: root.switchWidth
            rightMargin: 12
        }
        spacing: 14

        ActionButton {
            enabled: root.cameraDesk.canFind
            objectName: "findButton"
            text: "다시 찾기"

            onClicked: root.cameras.Find()
        }

        RowLayout {
            spacing: 8

            Label {
                text: "연결"
            }

            Label {
                color: Theme.ink
                font.bold: true
                text: root.cameraDesk.connectedText
            }
        }

        // It takes the room that is left and cuts off the ports that do not fit, so that they never push the last button out of the window.
        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true

            RowLayout {
                height: parent.height
                spacing: 8

                Label {
                    text: "네트워크"
                }

                RowLayout {
                    spacing: 14

                    Repeater {
                        model: root.cameraDesk.portLoads

                        PortMeter {}
                    }

                    Label {
                        text: "쓰는 포트 없음"
                        visible: root.cameraDesk.portLoads.length === 0
                    }
                }
            }
        }

        ActionButton {
            enabled: root.cameraDesk.canCaptureSet
            highlighted: true
            objectName: "captureButton"
            text: root.cameraDesk.captureText

            onClicked: root.cameraDesk.CaptureSet()
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        color: Theme.line
        height: 1
        width: parent.width
    }
}
