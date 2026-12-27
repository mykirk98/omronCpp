pragma ComponentBehavior: Bound

import QtQuick

// The verdict of the selected image in words, with the largest defects and what the part really is.
Card {
    id: root

    required property SelectionViewModel selection
    readonly property bool judged: selection.verdictKind === "ok" || selection.verdictKind === "ng"

    title: "판정"

    Text {
        color: Theme.getVerdictColor(root.selection.verdictKind)
        font.letterSpacing: 0.5
        font.pixelSize: root.judged ? 34 : 24
        font.weight: Font.ExtraBold
        height: 40
        text: root.selection.verdictText
        verticalAlignment: Text.AlignVCenter
    }

    Text {
        bottomPadding: 6
        color: Theme.muted
        font.pixelSize: Theme.text
        text: root.selection.detailText
        topPadding: 2
        width: parent.width
        wrapMode: Text.Wrap
    }

    Repeater {
        model: root.selection.listedRegions

        Item {
            id: region

            required property var modelData

            height: 25
            width: parent.width

            Rectangle {
                color: Theme.faintLine
                height: 1
                width: parent.width
            }

            Rectangle {
                id: number

                anchors.verticalCenter: parent.verticalCenter
                color: Theme.ng
                height: 18
                radius: 9
                width: 18

                Text {
                    anchors.centerIn: parent
                    color: "white"
                    font.bold: true
                    font.pixelSize: 11
                    text: region.modelData.number
                }
            }

            Text {
                anchors {
                    left: number.right
                    leftMargin: 6
                    verticalCenter: parent.verticalCenter
                }
                color: Theme.ink
                font.pixelSize: Theme.text
                text: "넓이"
            }

            Text {
                anchors {
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                }
                color: Theme.ink
                font.pixelSize: Theme.text
                text: region.modelData.areaText
            }
        }
    }

    Text {
        bottomPadding: 4
        color: Theme.muted
        font.pixelSize: Theme.text
        text: root.selection.moreRegionsText
        topPadding: 2
        visible: text !== ""
    }

    Column {
        spacing: 5
        topPadding: 3
        visible: root.selection.truthText !== ""
        width: parent.width

        Rectangle {
            color: Theme.line
            height: 1
            width: parent.width
        }

        Text {
            color: Theme.ink
            font.pixelSize: Theme.text
            text: root.selection.truthText
            textFormat: Text.PlainText
            width: parent.width
            wrapMode: Text.Wrap
        }

        Text {
            color: root.selection.matchKind === "miss" ? Theme.ng : Theme.ok
            font.pixelSize: Theme.text
            font.weight: root.selection.matchKind === "miss" ? Font.DemiBold : Font.Normal
            text: root.selection.matchText
            width: parent.width
            wrapMode: Text.Wrap
        }
    }
}
