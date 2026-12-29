pragma ComponentBehavior: Bound

import QtQuick

// How bright the newest image of the selected camera is, from black on the left to white on the right. Its height never changes, and it is hidden while the camera has no values to show.
Card {
    id: root

    // One for each bar, or none without an image.
    readonly property list<double> shares: settings.histogram
    readonly property real largestShare: Math.max(...shares)
    required property CameraSettingsViewModel settings

    title: "밝기 분포"
    visible: settings.kind === "values"

    Rectangle {
        id: chart

        // Whole pixels keep the bars as wide as each other.
        readonly property int barDistance: Math.floor(width / 64)

        color: "#f6f7f9"
        height: 54
        radius: 6
        width: parent.width

        Row {
            anchors {
                bottom: parent.bottom
                bottomMargin: 3
                horizontalCenter: parent.horizontalCenter
            }
            spacing: 1

            Repeater {
                // The number stays the same from one image to the next, so the bars are not made anew.
                model: root.shares.length

                Rectangle {
                    required property int index

                    anchors.bottom: parent.bottom
                    color: root.settings.clippedHigh && index === root.shares.length - 1 ? Theme.ng : "#5b6b85"
                    height: Math.max(1, 47 * root.shares[index] / root.largestShare)
                    objectName: "bar"
                    width: chart.barDistance - 1
                }
            }
        }
    }

    Item {
        height: 24
        width: parent.width

        Text {
            anchors.bottom: parent.bottom
            color: Theme.muted
            font.pixelSize: Theme.text
            text: "하얗게 날아간 곳"
        }

        Text {
            anchors {
                bottom: parent.bottom
                right: parent.right
            }
            color: root.settings.clippedHigh ? Theme.ng : Theme.ink
            font.bold: true
            font.pixelSize: Theme.text
            objectName: "clipped"
            text: root.settings.clippedText
        }
    }
}
