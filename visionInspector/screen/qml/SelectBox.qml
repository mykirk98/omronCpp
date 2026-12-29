pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic

// A box that shows the selected one of several texts, and a list of all of them when it is pressed. A text can hold characters that look like markup.
ComboBox {
    id: root

    // `objectName` of each line of the list.
    required property string lineName

    font.pixelSize: Theme.text
    implicitHeight: 32
    leftPadding: 9
    opacity: enabled ? 1 : 0.45
    rightPadding: 32

    background: Rectangle {
        border.color: root.visualFocus ? Theme.accent : Theme.controlLine
        border.width: root.visualFocus ? 2 : 1
        color: Theme.panel
        radius: 7
    }
    contentItem: Text {
        color: Theme.ink
        elide: Text.ElideMiddle
        font: root.font
        text: root.displayText
        textFormat: Text.PlainText
        verticalAlignment: Text.AlignVCenter
    }
    delegate: ItemDelegate {
        id: line

        required property int index
        required property string modelData

        highlighted: root.highlightedIndex === index
        horizontalPadding: root.leftPadding
        objectName: root.lineName
        width: ListView.view.width

        contentItem: Text {
            color: Theme.ink
            font: root.font
            text: line.modelData
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }

    // A dark theme of the computer must not change the list either.
    palette {
        dark: Theme.muted
        light: Theme.faintLine
        mid: Theme.controlLine
        midlight: Theme.faintLine
        window: Theme.panel
    }
}
