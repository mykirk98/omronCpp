pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// The saved images of the set that a person looks at, in cells like those of the live videos. The file that uses it shows it only while there is such a set.
Rectangle {
    id: root

    required property SetListModel sets

    component Tag: Label {
        color: Theme.viewLabel
        font.pixelSize: Theme.smallText
        height: 23
        leftPadding: 7
        rightPadding: 7
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        // Part of a pixel would blur the edge.
        width: Math.ceil(implicitWidth)
        y: 8

        background: Rectangle {
            color: "#94000000"
            radius: 5
        }
    }

    color: "#05070a"

    GridLayout {
        anchors.fill: parent
        columnSpacing: 2
        columns: Math.ceil(Math.sqrt(cells.count))
        rowSpacing: 2
        uniformCellHeights: true
        uniformCellWidths: true

        Repeater {
            id: cells

            // Another set makes every cell anew, so that no image of the last one stays in memory or under the texts of this one.
            model: root.sets.viewedImages

            Rectangle {
                id: cell

                required property var modelData

                Layout.fillHeight: true
                Layout.fillWidth: true
                color: Theme.view
                objectName: "setCell"

                Image {
                    id: picture

                    readonly property size room: Qt.size(width, height)

                    // Read the image only as large as the cell shows it. A whole image of the largest camera would take 49 MB.
                    function read() {
                        sourceSize = room;
                        source = cell.modelData.source;
                    }

                    // The layout gives a new cell its size later, and the image waits for that. After that the image is only stretched until the size stays the same, because a person who pulls at the window changes it many times a second.
                    onRoomChanged: {
                        if (width <= 0)
                            return;

                        if (status === Image.Null)
                            read();
                        else
                            resizeTimer.restart();
                    }

                    anchors.fill: parent
                    asynchronous: true
                    cache: false
                    fillMode: Image.PreserveAspectFit
                    objectName: "picture"
                    retainWhileLoading: true

                    Timer {
                        id: resizeTimer

                        interval: 200

                        // An image that cannot be read is not tried again, or the text that tells so would vanish for a moment. Nobody knows before now, because the size can change during the first read.
                        onTriggered: {
                            if (picture.status !== Image.Error)
                                picture.read();
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    color: "#c70c0e12"
                    visible: picture.status === Image.Error

                    Text {
                        anchors.centerIn: parent
                        color: "white"
                        font.bold: true
                        font.pixelSize: 14
                        text: "읽지 못함"
                    }
                }

                Tag {
                    elide: Text.ElideMiddle
                    font.family: Theme.fixedWidthFont
                    objectName: "nameTag"
                    text: cell.modelData.name
                    width: Math.min(Math.ceil(implicitWidth), cell.width - captionTag.width - 24)
                    x: 8
                }

                Tag {
                    id: captionTag

                    // Digits of the same width, so that the text does not jump from one set to the next.
                    font.features: ({
                            "tnum": 1
                        })
                    objectName: "captionTag"
                    text: cell.modelData.caption
                    x: cell.width - width - 8
                }
            }
        }
    }

    Rectangle {
        anchors {
            bottom: parent.bottom
            bottomMargin: 12
            horizontalCenter: parent.horizontalCenter
        }
        border.color: "#586172"
        color: "#db14171c"
        // A button that is only hidden keeps the keyboard, and the next key would press it again.
        enabled: visible
        height: 38
        objectName: "viewedBar"
        radius: height / 2
        visible: root.sets.viewedText !== ""
        width: liveButton.x + liveButton.width + 7

        Text {
            id: viewedText

            anchors.verticalCenter: parent.verticalCenter
            color: "white"
            font.pixelSize: Theme.text
            text: root.sets.viewedText
            x: 15
        }

        ActionButton {
            id: liveButton

            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Theme.smallText
            horizontalPadding: 10
            implicitHeight: 26
            objectName: "liveButton"
            text: "실시간으로"
            x: Math.ceil(viewedText.x + viewedText.width + 8)

            onClicked: root.sets.ShowLive()
        }
    }
}
