import QtQuick

// What the program does now or did last, and how many images are done.
Rectangle {
    id: root

    required property InspectorViewModel inspector

    color: Theme.statusBackground
    implicitHeight: 28

    // A path in the text can have any length. Its two ends tell the most.
    Text {
        id: status

        anchors {
            left: parent.left
            leftMargin: 12
            right: progress.left
            rightMargin: 12
            verticalCenter: parent.verticalCenter
        }
        color: Theme.muted
        elide: Text.ElideMiddle
        font.pixelSize: Theme.smallText
        objectName: "status"
        text: root.inspector.statusText
        textFormat: Text.PlainText
    }

    Text {
        id: progress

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
        objectName: "progress"
        text: root.inspector.progressText
    }

    Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }
}
