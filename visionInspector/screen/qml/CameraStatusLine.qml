import QtQuick

// What the camera workspace does now.
Rectangle {
    id: root

    required property CameraDeskViewModel cameraDesk

    color: Theme.statusBackground
    implicitHeight: 28

    Text {
        anchors.verticalCenter: parent.verticalCenter
        color: Theme.muted
        font.pixelSize: Theme.smallText
        text: root.cameraDesk.statusText
        x: 12
    }

    Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }
}
