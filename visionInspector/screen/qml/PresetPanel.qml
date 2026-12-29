import QtQuick

// The presets for the model of the selected camera, with the buttons that load one of them and save another one. Its height never changes, and it is hidden while the camera has no values to show.
Card {
    id: root

    required property CameraSettingsViewModel settings
    // Whether the window for saving is open. The workspace must not be changed until it closes.
    readonly property bool windowOpen: dialog.visible

    title: "저장한 설정"
    visible: settings.kind === "values"

    component SmallButton: ActionButton {
        font.pixelSize: Theme.smallText
        horizontalPadding: 10
        implicitHeight: 27
    }

    Item {
        height: 32
        width: parent.width

        Rectangle {
            anchors.fill: parent
            border.color: Theme.line
            color: Theme.panel
            radius: 7
            visible: box.count === 0

            Text {
                anchors {
                    fill: parent
                    leftMargin: 9
                }
                color: Theme.faint
                font.pixelSize: Theme.text
                text: "저장한 설정 없음"
                verticalAlignment: Text.AlignVCenter
            }
        }

        SelectBox {
            id: box

            anchors.fill: parent
            enabled: root.settings.canChange
            lineName: "preset"
            // The box selects the first of new names by itself.
            model: root.settings.presetNames
            objectName: "presetBox"
            visible: count > 0
        }
    }

    Row {
        spacing: 8
        topPadding: 6

        SmallButton {
            enabled: root.settings.canUsePresets && box.count > 0
            objectName: "loadButton"
            text: "불러오기"

            onClicked: root.settings.LoadPreset(box.currentIndex)
        }

        SmallButton {
            enabled: root.settings.canUsePresets
            objectName: "nameButton"
            text: "이름 붙여 저장"

            onClicked: dialog.open()
        }
    }

    PresetDialog {
        id: dialog

        objectName: "presetDialog"
        settings: root.settings

        onSaved: name => box.currentIndex = root.settings.presetNames.indexOf(name)
    }
}
