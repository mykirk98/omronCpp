import QtQuick
import QtQuick.Layouts

// How many images the list has and how they were judged, and the two rates or why there is none.
Rectangle {
    id: root

    required property InspectorViewModel inspector

    color: Theme.panel
    implicitHeight: 31

    component Label: Text {
        Layout.alignment: Qt.AlignBaseline
        color: Theme.ink
        font.pixelSize: Theme.text
        visible: text !== ""
    }

    RowLayout {
        anchors {
            fill: parent
            leftMargin: 12
            rightMargin: 12
        }
        spacing: 4

        Label {
            Layout.fillWidth: true
            elide: Text.ElideRight
            text: root.inspector.summaryText
        }

        Label {
            Layout.leftMargin: 14
            text: "불량을 잡은 비율"
            visible: root.inspector.caughtRateText !== ""
        }

        Label {
            font.bold: true
            text: root.inspector.caughtRateText
        }

        Label {
            Layout.leftMargin: 14
            text: "정상을 불량으로 잘못 본 비율"
            visible: root.inspector.falseAlarmRateText !== ""
        }

        Label {
            font.bold: true
            text: root.inspector.falseAlarmRateText
        }

        Label {
            Layout.leftMargin: 14
            color: Theme.muted
            font.pixelSize: Theme.smallText
            text: root.inspector.ratesNoteText
        }
    }

    Rectangle {
        color: Theme.line
        height: 1
        width: parent.width
    }

    Rectangle {
        anchors.bottom: parent.bottom
        color: Theme.faintLine
        height: 1
        width: parent.width
    }
}
