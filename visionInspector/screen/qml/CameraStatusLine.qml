import QtQuick

// What the camera workspace does now and where its sets are saved, and how many sets there are.
Rectangle {
    id: root

    required property CameraDeskViewModel cameraDesk

    color: Theme.statusBackground
    implicitHeight: 28

    // The folder in the text can have any length. Its two ends tell the most.
    Text {
        id: status

        anchors {
            left: parent.left
            leftMargin: 12
            right: setCount.left
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        color: Theme.muted
        elide: Text.ElideMiddle
        font.pixelSize: Theme.smallText
        objectName: "status"
        text: root.cameraDesk.statusText
        textFormat: Text.PlainText
    }

    Text {
        id: setCount

        anchors {
            baseline: status.baseline
            right: parent.right
            rightMargin: 12
        }
        color: Theme.muted
        font.features: ({
                "tnum": 1
            })
        font.pixelSize: Theme.smallText
        objectName: "setCount"
        text: root.cameraDesk.setCountText
    }

    Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }
}
