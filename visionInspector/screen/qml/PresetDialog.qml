import QtQuick
import QtQuick.Controls.Basic

// The window for saving the values of the selected camera under a name. It closes when they are saved, and when another camera is selected, whose values would get the name.
ModalWindow {
    id: root

    readonly property string cameraName: settings.defaultPresetName
    readonly property bool canSave: name !== "" && settings.canUsePresets && !saving
    // `text` would lack the letter that is still being composed, as in Korean.
    readonly property string name: nameField.displayText.trim()
    readonly property string saveErrorText: settings.saveErrorText
    // Whether the answer to a save is still to come, also when the window was closed meanwhile. The answers do not tell which save they are for, so there is only one at a time.
    property bool saving: false
    // Name that a person asked to save last since the window opened, or empty before the first time.
    property string savingName: ""
    required property CameraSettingsViewModel settings

    signal saved(name: string)

    function finish() {
        saving = false;
        if (savingName === "")
            return;

        saved(savingName);
        close();
    }

    function save() {
        saving = true;
        savingName = name;
        settings.SavePreset(name);
    }

    // This signal begins with a capital letter, for which QML has no handlers.
    Component.onCompleted: settings.PresetSaved.connect(finish)
    Component.onDestruction: settings.PresetSaved.disconnect(finish)
    onAboutToHide: savingName = ""
    onAboutToShow: nameField.text = cameraName
    onCameraNameChanged: close()
    onOpened: nameField.forceActiveFocus()
    onSaveErrorTextChanged: {
        if (saveErrorText === "")
            return;

        saving = false;
        // The button showed that the next key was for it, but no longer does after it was disabled.
        if (savingName !== "")
            nameField.forceActiveFocus();
    }

    closePolicy: Popup.CloseOnEscape
    width: 420

    contentItem: Column {
        Text {
            bottomPadding: 12
            color: Theme.ink
            font.bold: true
            font.pixelSize: 16
            height: 37
            text: "설정에 이름 붙여 저장"
            verticalAlignment: Text.AlignVCenter
        }

        Text {
            bottomPadding: 4
            color: Theme.muted
            font.pixelSize: Theme.smallText
            height: 23
            text: "이름"
            verticalAlignment: Text.AlignVCenter
        }

        TextField {
            id: nameField

            clip: true
            color: Theme.ink
            font.pixelSize: Theme.text
            height: 34
            leftPadding: 9
            objectName: "nameField"
            rightPadding: 9
            width: parent.width

            background: Rectangle {
                border.color: nameField.activeFocus ? Theme.accent : Theme.controlLine
                color: Theme.panel
                radius: 7
            }

            onAccepted: if (root.canSave)
                root.save()
        }

        Item {
            height: problem.height + 24
            visible: problem.text !== ""
            width: parent.width

            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 8
                border.color: Theme.errorLine
                color: Theme.errorBackground
                radius: 7
            }

            Text {
                id: problem

                color: Theme.errorInk
                font.pixelSize: Theme.text
                lineHeight: 1.25
                text: root.savingName !== "" ? root.saveErrorText : ""
                width: parent.width - 24
                wrapMode: Text.Wrap
                x: 12
                y: 16
            }
        }

        Item {
            height: 48
            width: parent.width

            // Next to the buttons, so that nothing moves while a person types.
            Text {
                // The list of the names is only here because `HasPreset` does not tell when its answer changes.
                readonly property bool replacing: root.settings.presetNames.length > 0 && root.settings.HasPreset(root.name)

                color: Theme.warningInk
                font.pixelSize: Theme.smallText
                text: replacing ? "같은 이름의 설정이 있습니다. 저장하면 바꿉니다." : ""
                width: buttons.x - 8
                wrapMode: Text.Wrap
                y: 6
            }

            Row {
                id: buttons

                anchors {
                    bottom: parent.bottom
                    right: parent.right
                }
                spacing: 8

                ActionButton {
                    objectName: "cancelButton"
                    text: "취소"

                    onClicked: root.close()
                }

                ActionButton {
                    enabled: root.canSave
                    highlighted: true
                    objectName: "saveButton"
                    text: "저장"

                    onClicked: root.save()
                }
            }
        }
    }
}
