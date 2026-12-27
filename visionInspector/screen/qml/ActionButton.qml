import QtQuick
import QtQuick.Controls.Basic

// A button with text. The highlighted one of a group is what a person usually presses next.
Button {
    id: root

    font.pixelSize: Theme.text
    horizontalPadding: 13
    implicitHeight: 32
    // Part of a pixel would blur the border.
    implicitWidth: Math.ceil(implicitContentWidth + leftPadding + rightPadding)
    opacity: enabled ? 1 : 0.45

    background: Rectangle {
        border.color: root.highlighted ? Theme.accent : Theme.controlLine
        color: root.highlighted ? Qt.darker(Theme.accent, root.down ? 1.2 : 1) : root.down ? Theme.faintLine : Theme.panel
        radius: 7

        // The next key is for this button. The mockup shows this the way the browser does, with a ring around the button.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -3
            border.color: Theme.accent
            border.width: 2
            color: "transparent"
            radius: 10
            visible: root.visualFocus
        }
    }
    contentItem: Text {
        color: root.highlighted ? "white" : Theme.ink
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        text: root.text
        verticalAlignment: Text.AlignVCenter
    }
}
