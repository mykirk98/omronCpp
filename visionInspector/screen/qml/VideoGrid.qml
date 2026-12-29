pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

// The videos of the checked cameras side by side, or one of them alone. It gets all it shows from `cameraDesk`, and its size from the file that uses it.
Rectangle {
    id: root

    required property CameraDeskViewModel cameraDesk
    // How many cells there are, on the screen or not.
    readonly property alias count: cells.count
    // Only the cell of the selected camera is on the screen, whichever camera that is.
    property bool enlarged: false
    property bool liveDotLit: true
    readonly property string selectedSerial: cameraDesk.selectedSerial

    function hasCell(serial: string): bool {
        for (let index = 0; index < cells.count; ++index) {
            if ((cells.itemAt(index) as VideoCell).serial === serial)
                return true;
        }

        return false;
    }

    // A camera that was connected just then has its cell already, because the cells change before the selection.
    onSelectedSerialChanged: {
        if (!hasCell(selectedSerial))
            enlarged = false;
    }

    color: "#05070a"

    // An animation would draw the window anew sixty times a second, far more often than images arrive.
    Timer {
        interval: 700
        repeat: true
        running: root.visible && cells.count > 0

        onTriggered: root.liveDotLit = !root.liveDotLit
    }

    GridLayout {
        anchors.fill: parent
        columnSpacing: 2
        columns: Math.ceil(Math.sqrt(cells.count))
        rowSpacing: 2
        uniformCellHeights: true
        uniformCellWidths: true

        Repeater {
            id: cells

            model: root.cameraDesk.cells

            VideoCell {
                Layout.fillHeight: true
                Layout.fillWidth: true
                enlarged: root.enlarged && selected
                frames: root.cameraDesk.frames
                liveDotLit: root.liveDotLit
                selected: serial === root.selectedSerial
                // The other cells are only hidden, so that their videos go on.
                visible: selected || !root.enlarged

                onEnlargeToggled: root.enlarged = !root.enlarged
                onSelectRequested: root.cameraDesk.Select(serial)
            }

            // The program selects another camera next, which nobody asked to enlarge.
            onItemRemoved: (index, item) => {
                if ((item as VideoCell).enlarged)
                    root.enlarged = false;
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.view
        visible: cells.count === 0

        Column {
            anchors.centerIn: parent
            spacing: 18

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                color: Theme.viewTitle
                font.bold: true
                font.pixelSize: 15
                text: "연결한 카메라가 없습니다"
            }

            Text {
                color: Theme.viewText
                font.pixelSize: Theme.text
                text: "왼쪽 목록에서 카메라를 체크하면 연결하고 영상을 보여줍니다."
            }
        }
    }
}
