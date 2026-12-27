import QtQuick
import QtQuick.Controls.Basic

// The question whether to quit while an inspection runs, which goes on behind it.
ModalWindow {
    id: root

    required property InspectorViewModel inspector

    // The answer that changes nothing is the first one for the keyboard.
    onOpened: keepButton.forceActiveFocus()

    // Only an answer closes it, because the view model has to know the answer.
    closePolicy: Popup.NoAutoClose
    visible: inspector.quitPromptVisible
    width: 330

    Shortcut {
        enabled: root.visible
        sequences: [StandardKey.Cancel]

        onActivated: root.inspector.KeepRunning()
    }

    contentItem: Column {
        Text {
            color: Theme.ink
            font.bold: true
            font.pixelSize: 16
            text: "검사를 멈추고 끌까요?"
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            topPadding: 18

            ActionButton {
                id: keepButton

                objectName: "keepButton"
                text: "계속"

                onClicked: root.inspector.KeepRunning()
            }

            ActionButton {
                highlighted: true
                objectName: "quitButton"
                text: "끄기"

                onClicked: root.inspector.ConfirmQuit()
            }
        }
    }
}
