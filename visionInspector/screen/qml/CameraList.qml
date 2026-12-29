pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

// The cameras that were found, with a check that connects each of them. It needs only `cameraDesk`. It is 236 wide unless told otherwise, and whoever uses it sets its height.
Rectangle {
    id: root

    required property CameraDeskViewModel cameraDesk

    // The color of a status. A status without a color of its own gets the other one.
    function getStatusColor(kind: string, otherColor: color): color {
        return kind === "connected" ? Theme.ok : kind === "lost" ? Theme.ng : kind === "inspecting" ? Theme.accent : otherColor;
    }

    // Move the lines no farther than it takes to see one of them.
    function showLine(line: Item) {
        lines.contentY = Math.max(Math.min(lines.contentY, line.y), line.y + line.height - lines.height);
    }

    color: Theme.panel
    implicitWidth: 236

    Text {
        id: title

        color: Theme.muted
        font.pixelSize: Theme.smallText
        font.weight: Font.DemiBold
        height: 34
        text: cameras.count === 0 ? "카메라" : `카메라 ${cameras.count}대`
        topPadding: 3
        verticalAlignment: Text.AlignVCenter
        x: 12
    }

    Text {
        anchors.top: title.bottom
        color: Theme.muted
        font.pixelSize: Theme.text
        text: "찾은 카메라가 없습니다."
        topPadding: 17
        // Nobody knows during a search.
        visible: cameras.count === 0 && root.cameraDesk.canFind
        x: 12
    }

    // Not a ListView, which removes the lines that are out of sight, and the focus with them.
    Flickable {
        id: lines

        ScrollBar.vertical: ScrollBar {}

        anchors {
            bottom: parent.bottom
            left: parent.left
            right: edge.left
            top: title.bottom
        }
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        contentHeight: column.height
        objectName: "lines"

        Column {
            id: column

            width: lines.width

            Repeater {
                id: cameras

                model: root.cameraDesk.list

                delegate: Rectangle {
                    id: line

                    required property string serial
                    required property string name
                    required property string detailText
                    required property string statusText
                    required property string statusKind
                    required property bool checked
                    required property bool checkable
                    readonly property bool selected: serial === root.cameraDesk.selectedSerial

                    color: selected ? Theme.selectedBackground : Theme.panel
                    height: detailLabel.y + detailLabel.height + 7
                    objectName: "cameraLine"
                    width: column.width

                    MouseArea {
                        anchors.fill: parent

                        onClicked: root.cameraDesk.Select(line.serial)
                    }

                    // A check that cannot be changed lets a press through, which must not count as one on the line.
                    MouseArea {
                        anchors.fill: check
                    }

                    Rectangle {
                        color: Theme.faintLine
                        height: 1
                        width: parent.width
                    }

                    Rectangle {
                        color: Theme.accent
                        height: parent.height - 1
                        visible: line.selected
                        width: 3
                        y: 1
                    }

                    CheckBox {
                        id: check

                        Accessible.name: `${line.name} 연결`
                        anchors.verticalCenter: nameLabel.verticalCenter
                        checked: line.checked
                        contentItem: null
                        enabled: line.checkable
                        // Only the list changes the check, because the program does not take over every press.
                        nextCheckState: () => checkState
                        objectName: "check"
                        opacity: enabled ? 1 : 0.45
                        // Room around the box that can be pressed too.
                        padding: 6
                        x: 6

                        indicator: Rectangle {
                            border.color: check.checked ? Theme.accent : "#767676"
                            color: check.checked ? Theme.accent : Theme.panel
                            implicitHeight: 15
                            implicitWidth: 15
                            radius: 3
                            x: check.padding
                            y: check.padding

                            Shape {
                                anchors.fill: parent
                                preferredRendererType: Shape.CurveRenderer
                                visible: check.checked

                                ShapePath {
                                    capStyle: ShapePath.RoundCap
                                    fillColor: "transparent"
                                    joinStyle: ShapePath.RoundJoin
                                    strokeColor: "white"
                                    strokeWidth: 2

                                    PathPolyline {
                                        path: [Qt.point(3.5, 8), Qt.point(6.3, 11), Qt.point(11.5, 4)]
                                    }
                                }
                            }

                            // Not only with `visualFocus`, which stays off when a search gives the keys back to the box. A press of the mouse does not give them to a box on macOS.
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                border.color: Theme.accent
                                border.width: 2
                                color: "transparent"
                                objectName: "focusRing"
                                radius: 6
                                visible: check.activeFocus
                            }
                        }

                        onClicked: root.cameraDesk.Check(line.serial, !line.checked)
                        onVisualFocusChanged: {
                            if (visualFocus)
                                root.showLine(line);
                        }
                    }

                    Text {
                        id: nameLabel

                        color: Theme.ink
                        font.family: Theme.fixedWidthFont
                        font.pixelSize: Theme.text
                        font.weight: Font.DemiBold
                        height: Math.max(implicitHeight, 18)
                        objectName: "name"
                        text: line.name
                        textFormat: Text.PlainText
                        verticalAlignment: Text.AlignVCenter
                        width: statusLabel.x - x - 6
                        wrapMode: Text.Wrap
                        x: 40
                        y: 8
                    }

                    Row {
                        id: statusLabel

                        anchors {
                            right: parent.right
                            rightMargin: 12
                            verticalCenter: nameLabel.verticalCenter
                        }
                        objectName: "status"
                        spacing: 5

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            color: root.getStatusColor(line.statusKind, Theme.idle)
                            height: 8
                            radius: 4
                            width: 8
                        }

                        Text {
                            color: root.getStatusColor(line.statusKind, Theme.muted)
                            font.pixelSize: Theme.smallText
                            font.weight: line.statusKind === "lost" ? Font.DemiBold : Font.Normal
                            objectName: "statusText"
                            text: line.statusText
                        }
                    }

                    Text {
                        id: detailLabel

                        anchors.top: nameLabel.bottom
                        anchors.topMargin: 3
                        color: Theme.muted
                        font.pixelSize: Theme.smallText
                        lineHeight: 18
                        lineHeightMode: Text.FixedHeight
                        objectName: "detail"
                        text: line.detailText
                        textFormat: Text.PlainText
                        width: parent.width - x - 12
                        wrapMode: Text.Wrap
                        x: nameLabel.x
                    }
                }
            }
        }
    }

    Rectangle {
        id: edge

        anchors.right: parent.right
        color: Theme.line
        height: parent.height
        width: 1
    }
}
