pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// The video of one camera and what is written on it. The texts are the roles of `VideoCellModel`.
Rectangle {
    id: root

    // The cell is the only one on the screen.
    required property bool enlarged
    required property FrameRouter frames
    // The dot beside the name blinks as long as images arrive.
    required property bool liveDotLit
    required property string lostText
    required property string name
    required property string overlayKind
    required property string overlayText
    required property string rateText
    required property bool selected
    required property string serial

    signal enlargeToggled
    signal selectRequested

    component Tag: Label {
        color: Theme.viewLabel
        font.pixelSize: Theme.smallText
        height: 23
        leftPadding: 7
        rightPadding: 7
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
        visible: text !== ""
        // Part of a pixel would blur the edge.
        width: Math.ceil(implicitWidth)

        background: Rectangle {
            color: "#94000000"
            radius: 5
        }
    }

    color: Theme.view
    objectName: "videoCell"

    // It counts the presses on this cell alone. A `MouseArea` would take the second of two fast presses on the button below for a double one, once the first has hidden that button.
    TapHandler {
        // The first of two presses selects the camera at once, so that one press alone need not wait for another. The second one does so too, because the program may have selected another camera meanwhile.
        onTapped: {
            root.selectRequested();
            if (tapCount % 2 === 0)
                root.enlargeToggled();
        }
    }

    VideoItem {
        anchors.fill: parent
        camera: root.serial
        router: root.frames
    }

    Tag {
        id: rateTag

        // Digits of the same width, so that a changing number does not make the text jump.
        font.features: ({
                "tnum": 1
            })
        objectName: "rateTag"
        text: root.rateText
        x: root.width - width - 8
        y: 8
    }

    Tag {
        color: Theme.markInk
        font.bold: true
        objectName: "lostTag"
        text: root.lostText
        x: 8
        y: root.height - height - 8

        background: Rectangle {
            color: Theme.markBackground
            radius: 5
        }
    }

    Rectangle {
        anchors.fill: parent
        color: "#c70c0e12"
        visible: root.overlayText !== ""

        Column {
            id: overlay

            anchors.centerIn: parent
            spacing: 8
            width: parent.width - 24

            // The first line tells what happened, and the second one what comes next.
            Repeater {
                model: root.overlayText.split("\n")

                Text {
                    required property int index
                    required property string modelData

                    color: index > 0 ? "#c9d0d9" : root.overlayKind === "lost" ? "#ff8b82" : "white"
                    font.bold: index === 0
                    font.pixelSize: index === 0 ? 14 : Theme.text
                    horizontalAlignment: Text.AlignHCenter
                    objectName: "overlayLine"
                    text: modelData
                    width: overlay.width
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    // It is in front of the shade, whose text does not tell which camera it is about.
    Tag {
        elide: Text.ElideMiddle
        font.family: Theme.fixedWidthFont
        leftPadding: root.overlayText === "" ? 20 : 7
        objectName: "nameTag"
        text: root.name
        // By the texts and not by what is visible, because a hidden cell keeps its size.
        width: Math.min(Math.ceil(implicitWidth), root.width - 16 - (root.rateText === "" ? 0 : rateTag.width + 8))
        x: 8
        y: 8

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            color: "#35c46a"
            height: 7
            opacity: root.liveDotLit ? 1 : 0.25
            radius: 3.5
            visible: root.overlayText === ""
            width: 7
            x: 7
        }
    }

    Rectangle {
        anchors.fill: parent
        border.color: "#4c8dff"
        border.width: 2
        color: "transparent"
        objectName: "selectionFrame"
        visible: root.selected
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
        enabled: root.enlarged
        height: 38
        objectName: "enlargedBar"
        radius: height / 2
        visible: root.enlarged
        width: gridButton.x + gridButton.width + 7

        Text {
            id: enlargedText

            anchors.verticalCenter: parent.verticalCenter
            color: "white"
            font.pixelSize: Theme.text
            text: `${root.name}만 크게 보는 중`
            textFormat: Text.PlainText
            x: 15
        }

        ActionButton {
            id: gridButton

            anchors.verticalCenter: parent.verticalCenter
            font.pixelSize: Theme.smallText
            horizontalPadding: 10
            implicitHeight: 26
            objectName: "gridButton"
            text: "격자로"
            x: Math.ceil(enlargedText.x + enlargedText.width + 8)

            onClicked: root.enlargeToggled()
        }
    }
}
