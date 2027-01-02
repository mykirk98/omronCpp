pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// The sets of images that were captured, and the press that shows one of them. It needs only `sets`, and whoever uses it sets its width. It makes only the tiles that can be seen, so there may be any number of sets.
Rectangle {
    id: root

    required property SetListModel sets

    color: Theme.panel
    implicitHeight: 106

    // The view learns of a new set from the same signal, maybe later than this.
    Connections {
        function onRowsInserted() {
            Qt.callLater(tiles.positionViewAtEnd);
        }

        target: root.sets
    }

    Item {
        id: head

        height: 30
        objectName: "head"
        width: parent.width
        y: 1

        Text {
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.ink
            font.bold: true
            font.pixelSize: Theme.text
            objectName: "countText"
            text: root.sets.headText
            x: 12
        }

        Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.muted
            font.pixelSize: Theme.text
            objectName: "worstText"
            text: root.sets.splitText === "" ? root.sets.worstText : `${root.sets.worstText} · ${root.sets.splitText}`
            textFormat: Text.StyledText
        }

        Rectangle {
            anchors.bottom: parent.bottom
            color: Theme.faintLine
            height: 1
            width: parent.width
        }
    }

    ListView {
        id: tiles

        ScrollBar.horizontal: ScrollBar {
            // Otherwise it would cover the numbers.
            bottomPadding: 0
            minimumSize: 0.05
        }

        anchors {
            bottom: parent.bottom
            left: parent.left
            right: parent.right
            top: head.bottom
            topMargin: 3
        }
        clip: true
        leftMargin: 12
        model: root.sets
        orientation: ListView.Horizontal
        rightMargin: 12
        spacing: 6

        delegate: Rectangle {
            id: tile

            required property int index
            required property string numberText
            required property list<bool> missingFlags
            required property string badgeText
            required property string badgeKind
            readonly property bool viewed: index === root.sets.viewedIndex

            border.color: viewed ? Theme.accent : "transparent"
            color: viewed ? Theme.selectedBackground : Theme.panel
            height: 70
            objectName: "setTile"
            radius: 7
            width: 84

            TapHandler {
                onTapped: root.sets.View(tile.index)
            }

            Rectangle {
                id: picture

                clip: true
                color: "black"
                height: 44
                width: 76
                x: 4
                y: 4

                Grid {
                    id: grid

                    readonly property int rowCount: Math.ceil(tile.missingFlags.length / columns)

                    columns: tile.missingFlags.length <= 4 ? 2 : 3
                    spacing: 1

                    Repeater {
                        model: tile.missingFlags

                        Rectangle {
                            id: camera

                            required property bool modelData

                            color: modelData ? "#3a1c1a" : "#20242b"
                            // In whole pixels, so that the last row and the last column may lose one.
                            height: Math.ceil((picture.height + grid.spacing) / grid.rowCount) - grid.spacing
                            objectName: "camera"
                            width: Math.ceil((picture.width + grid.spacing) / grid.columns) - grid.spacing

                            // The part that the camera sees.
                            Rectangle {
                                anchors.centerIn: parent
                                color: "#9aa1ab"
                                height: 2 * radius
                                radius: Math.round(camera.width * 0.23)
                                visible: !camera.modelData
                                width: 2 * radius
                            }
                        }
                    }
                }
            }

            // Cover the corners of the picture, which makes them round.
            Rectangle {
                anchors.fill: picture
                anchors.margins: -3
                border.color: tile.color
                border.width: 3
                color: "transparent"
                radius: 8
            }

            Text {
                anchors.verticalCenter: badge.verticalCenter
                color: Theme.ink
                font.pixelSize: 11
                fontSizeMode: Text.HorizontalFit
                height: badge.height
                minimumPixelSize: 7
                objectName: "number"
                text: tile.numberText
                verticalAlignment: Text.AlignVCenter
                width: picture.width - badge.width - 2
                x: 4
            }

            Rectangle {
                id: badge

                anchors {
                    right: picture.right
                    top: picture.bottom
                    topMargin: 2
                }
                color: Theme.getVerdictBackground(tile.badgeKind)
                height: 16
                objectName: "badge"
                radius: 4
                width: Math.ceil(badgeLabel.width) + 8

                Text {
                    id: badgeLabel

                    anchors.centerIn: parent
                    color: Theme.getVerdictColor(tile.badgeKind)
                    font.bold: true
                    font.pixelSize: 10
                    text: tile.badgeText
                }
            }
        }
    }

    Text {
        anchors.top: tiles.top
        color: Theme.muted
        font.pixelSize: Theme.text
        text: "「동시 촬영」을 누르면 연결한 카메라 모두로 같은 순간을 찍어 여기에 묶음으로 보여줍니다."
        topPadding: 22
        visible: tiles.count === 0
        x: 12
    }

    Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }
}
