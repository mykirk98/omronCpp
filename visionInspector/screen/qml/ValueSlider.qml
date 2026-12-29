import QtQuick
import QtQuick.Controls.Basic

// A slider whose bar is filled up to its handle.
Slider {
    id: root

    implicitHeight: 22
    opacity: enabled ? 1 : 0.45
    padding: 0

    background: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        border.color: Theme.controlLine
        color: Theme.faintLine
        height: 8
        radius: 4
        width: root.width

        Rectangle {
            color: Theme.accent
            height: parent.height
            radius: 4
            width: root.handle.x + root.handle.width / 2
        }
    }
    handle: Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        border.color: root.visualFocus ? Theme.ink : Theme.accent
        color: Theme.accent
        height: 16
        radius: 8
        width: 16
        x: root.visualPosition * (root.width - width)
    }
}
