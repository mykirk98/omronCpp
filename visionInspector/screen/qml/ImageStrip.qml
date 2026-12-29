pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// The list of images. It makes only the tiles that can be seen, so it may have any length.
Rectangle {
    id: root

    required property InspectionListModel list
    required property bool liveMode
    // The tiles do not ask for their images meanwhile. Qt reads what was asked for last first, so an inspection that adds tiles all the time would keep the large image waiting.
    required property bool readingLargeImage
    required property SelectionViewModel selection
    readonly property alias count: tiles.count
    readonly property int selectedIndex: selection.index
    property bool selecting: false

    function showSelected() {
        if (selectedIndex >= 0)
            tiles.positionViewAtIndex(selectedIndex, ListView.Center);
    }

    // The list of the other mode begins at its first line, also when the same line is selected in both.
    onListChanged: Qt.callLater(showSelected)
    // A tile that a person pressed stays under the pointer.
    onSelectedIndexChanged: {
        if (!selecting)
            showSelected();
    }

    implicitHeight: 98
    color: Theme.panel

    // A new inspection of the same images changes all lines at once, and the view then goes back to the first one.
    Connections {
        function onModelReset() {
            Qt.callLater(root.showSelected);
        }

        target: root.list
    }

    ListView {
        id: tiles

        ScrollBar.horizontal: ScrollBar {
            minimumSize: 0.05
        }

        anchors.fill: parent
        anchors.topMargin: 6
        clip: true
        leftMargin: 12
        model: root.list
        objectName: "tiles"
        orientation: ListView.Horizontal
        rightMargin: 12
        spacing: 4

        delegate: Rectangle {
            id: tile

            required property int index
            required property int number
            required property string name
            required property url thumbnail
            required property bool inspected
            required property bool unreadable
            required property string badgeText
            required property string badgeKind
            required property string mismatchText
            readonly property bool selected: index === root.selectedIndex

            border.color: selected ? Theme.accent : "transparent"
            color: selected ? Theme.selectedBackground : Theme.panel
            height: 84
            objectName: "tile"
            radius: 7
            width: 66

            HoverHandler {
                id: hover
            }

            ToolTip {
                id: toolTip

                delay: 500
                objectName: "toolTip"
                text: tile.badgeKind === "none" ? `${tile.name} · 판정 안 함` : tile.name
                visible: hover.hovered

                // A file name can hold characters that look like markup.
                contentItem: Text {
                    color: toolTip.palette.toolTipText
                    font: toolTip.font
                    text: toolTip.text
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }

            TapHandler {
                onTapped: {
                    root.selecting = true;
                    root.selection.Select(tile.index);
                    root.selecting = false;
                }
            }

            Rectangle {
                id: thumb

                color: Theme.view
                height: 58
                opacity: tile.inspected ? 1 : 0.35
                width: 58
                x: 4
                y: 4

                Image {
                    anchors.fill: parent
                    asynchronous: true
                    cache: false
                    fillMode: Image.PreserveAspectCrop
                    objectName: "thumbnail"
                    sourceSize.height: height

                    Binding on source {
                        restoreMode: Binding.RestoreNone
                        value: tile.unreadable ? "" : tile.thumbnail
                        when: !root.readingLargeImage
                    }
                }

                Text {
                    anchors.centerIn: parent
                    color: Theme.viewText
                    font.pixelSize: 11
                    horizontalAlignment: Text.AlignHCenter
                    text: "읽지\n못함"
                    visible: tile.unreadable
                }
            }

            // Cover the corners of the image, which makes them round.
            Rectangle {
                anchors.fill: thumb
                anchors.margins: -3
                border.color: tile.color
                border.width: 3
                color: "transparent"
                radius: 8
            }

            Rectangle {
                color: Theme.markBackground
                height: 15
                radius: 3
                visible: tile.mismatchText !== ""
                width: mismatch.width + 6
                x: 5
                y: 5

                Text {
                    id: mismatch

                    anchors.centerIn: parent
                    color: Theme.markInk
                    font.bold: true
                    font.pixelSize: 10
                    text: tile.mismatchText
                }
            }

            Text {
                anchors.verticalCenter: badge.verticalCenter
                color: Theme.ink
                font.pixelSize: 11
                fontSizeMode: Text.HorizontalFit
                height: badge.height
                minimumPixelSize: 7
                text: String(tile.number).padStart(3, "0")
                verticalAlignment: Text.AlignVCenter
                width: thumb.width - (badge.visible ? badge.width + 2 : 0)
                x: 4
            }

            Rectangle {
                id: badge

                anchors {
                    right: thumb.right
                    top: thumb.bottom
                    topMargin: 2
                }
                color: Theme.getVerdictBackground(tile.badgeKind)
                height: 16
                radius: 4
                visible: tile.badgeText !== ""
                width: badgeText.width + 8

                Text {
                    id: badgeText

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
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.muted
        font.pixelSize: Theme.text
        text: root.liveMode ? "찍은 이미지가 여기에 차례로 쌓입니다." : "이미지 폴더를 고르면 여기에 목록이 나옵니다."
        visible: tiles.count === 0
        x: 12
    }
}
