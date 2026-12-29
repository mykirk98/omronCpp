import QtQuick
import QtQuick.Controls.Basic

// One of several buttons side by side, of which one is selected.
Button {
    id: root

    property int leftRadius: 0
    property int rightRadius: 0
    required property bool selected

    font.pixelSize: Theme.text
    horizontalPadding: 13
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45

    background: Rectangle {
        border.color: Theme.accent
        border.width: root.visualFocus ? 2 : 0
        bottomLeftRadius: root.leftRadius
        bottomRightRadius: root.rightRadius
        color: root.selected ? Theme.ink : Theme.panel
        topLeftRadius: root.leftRadius
        topRightRadius: root.rightRadius
    }
    contentItem: Text {
        color: root.selected ? "white" : Theme.ink
        font: root.font
        text: root.text
        verticalAlignment: Text.AlignVCenter
    }
}
