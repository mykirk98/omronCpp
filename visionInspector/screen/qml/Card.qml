import QtQuick

// A titled box of the column on the right. It is as high as the items in it.
Rectangle {
    id: root

    required property string title
    default property alias content: column.data

    implicitHeight: column.height + 17
    border.color: Theme.line
    color: Theme.panel
    radius: 8

    Column {
        id: column

        anchors {
            left: parent.left
            leftMargin: 13
            right: parent.right
            rightMargin: 13
            top: parent.top
            topMargin: 8
        }

        Text {
            bottomPadding: 4
            color: Theme.muted
            font.pixelSize: Theme.smallText
            font.weight: Font.DemiBold
            text: root.title
        }
    }
}
