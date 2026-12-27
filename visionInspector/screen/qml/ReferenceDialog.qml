pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs

// The window for making a reference. It opens empty, and whatever closes it also stops what it started.
Popup {
    id: root

    property url folder
    required property bool liveMode
    required property ReferenceViewModel reference
    // `text` would lack the letter that is still being composed, as in Korean.
    readonly property string name: nameField.displayText.trim()
    readonly property bool creating: reference.creating

    function cancel() {
        if (creating) {
            // The window stays until this has ended, because it may still end with a problem to show. The number of images is gone from here on, so the folder goes too.
            folder = "";
            reference.Cancel();
        } else {
            close();
        }
    }

    function selectFolder(selected: url) {
        folder = selected;
        reference.CountImages(selected);
    }

    // The folder is shown as a path and not as an address, where many characters look different.
    function getPath(address: url): string {
        return decodeURIComponent(address.toString().replace("file://", ""));
    }

    onAboutToHide: reference.Cancel()
    onAboutToShow: {
        nameField.clear();
        folder = "";
    }
    onCreatingChanged: {
        // An item that is not visible would keep the focus and get the keys. A ring that was around the pressed button moves along.
        if (creating)
            cancelButton.forceActiveFocus(createButton.visualFocus ? Qt.TabFocusReason : Qt.OtherFocusReason);
        else if (reference.errorText === "")
            close();
        else
            nameField.forceActiveFocus();
    }
    onOpened: nameField.forceActiveFocus()

    anchors.centerIn: Overlay.overlay
    closePolicy: Popup.NoAutoClose
    focus: true
    horizontalPadding: 20
    modal: true
    verticalPadding: 18
    width: 470

    Overlay.modal: Rectangle {
        color: "#7314171c"
    }
    background: Rectangle {
        color: Theme.panel
        radius: 10
    }

    component Label: Text {
        bottomPadding: 4
        color: Theme.muted
        font.pixelSize: Theme.smallText
        height: topPadding + 23
        verticalAlignment: Text.AlignVCenter
    }

    Shortcut {
        // Where the system has no window of its own for folders, the key closes the one that Qt draws in this window.
        enabled: root.visible && !folderDialog.visible
        sequences: [StandardKey.Cancel]

        onActivated: root.cancel()
    }

    FolderDialog {
        id: folderDialog

        onAccepted: root.selectFolder(selectedFolder)
    }

    contentItem: Column {
        Text {
            bottomPadding: 12
            color: Theme.ink
            font.bold: true
            font.pixelSize: 16
            height: 37
            text: root.creating ? "검사 기준을 만드는 중" : "검사 기준 만들기"
            verticalAlignment: Text.AlignVCenter
        }

        Column {
            visible: !root.creating
            width: parent.width

            Label {
                text: "이름"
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
            }

            Row {
                spacing: 4

                Label {
                    text: "정상 이미지 폴더"
                    topPadding: 12
                }

                Label {
                    text: "· 40장 이상을 권합니다"
                    topPadding: 12
                }
            }

            Item {
                height: 32
                width: parent.width

                Rectangle {
                    anchors {
                        left: parent.left
                        right: folderButton.left
                        rightMargin: 8
                        verticalCenter: parent.verticalCenter
                    }
                    border.color: Theme.line
                    color: Theme.panel
                    height: 27
                    radius: 6

                    Text {
                        anchors {
                            fill: parent
                            leftMargin: 9
                            rightMargin: 9
                        }
                        color: root.folder.toString() === "" ? Theme.faint : Theme.ink
                        elide: Text.ElideMiddle
                        font.family: root.folder.toString() === "" ? nameField.font.family : Theme.fixedWidthFont
                        font.pixelSize: Theme.smallText
                        text: root.folder.toString() === "" ? "고르지 않음" : root.getPath(root.folder)
                        textFormat: Text.PlainText
                        verticalAlignment: Text.AlignVCenter
                    }
                }

                ActionButton {
                    id: folderButton

                    anchors.right: parent.right
                    objectName: "folderButton"
                    text: "폴더 선택"

                    onClicked: folderDialog.open()
                }
            }

            // This keeps its place while it is empty, so that nothing moves when the images are counted.
            Text {
                color: Theme.muted
                font.pixelSize: Theme.smallText
                height: Math.max(implicitHeight, 23)
                text: root.reference.foundText
                topPadding: 6
                width: parent.width
                wrapMode: Text.Wrap
            }

            Label {
                text: "쓰는 모드"
                topPadding: 12
            }

            Row {
                spacing: 4

                Text {
                    id: mode

                    color: Theme.ink
                    font.pixelSize: Theme.text
                    height: 20
                    text: root.liveMode ? "실시간 캡처" : "데이터셋"
                    verticalAlignment: Text.AlignVCenter
                }

                Text {
                    anchors.baseline: mode.baseline
                    color: Theme.muted
                    font.pixelSize: Theme.smallText
                    text: root.liveMode ? "· 카메라로 찍은 이미지를 검사할 때만 씁니다" : "· 데이터셋 이미지를 검사할 때만 씁니다"
                }
            }

            Item {
                height: problem.height + 28
                visible: problem.text !== ""
                width: parent.width

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 12
                    border.color: Theme.errorLine
                    color: Theme.errorBackground
                    radius: 7
                }

                Text {
                    id: problem

                    color: Theme.errorInk
                    font.pixelSize: Theme.text
                    lineHeight: 1.25
                    text: root.reference.errorText
                    textFormat: Text.PlainText
                    width: parent.width - 24
                    wrapMode: Text.Wrap
                    x: 12
                    y: 20
                }
            }
        }

        Column {
            visible: root.creating
            width: parent.width

            Rectangle {
                color: "#e6e9ee"
                height: 8
                radius: 4
                width: parent.width

                Rectangle {
                    color: Theme.accent
                    height: parent.height
                    objectName: "bar"
                    radius: 4
                    width: root.reference.progressTotal > 0 ? parent.width * root.reference.progressDone / root.reference.progressTotal : 0
                }
            }

            Text {
                color: Theme.muted
                font.pixelSize: Theme.smallText
                text: {
                    if (root.reference.computing)
                        return "계산하는 중";

                    // The images are still being listed.
                    if (root.reference.progressTotal === 0)
                        return "";

                    return `${root.reference.progressDone} / ${root.reference.progressTotal}`;
                }
                height: 25
                topPadding: 6
                verticalAlignment: Text.AlignVCenter
                width: parent.width
            }
        }

        Row {
            anchors.right: parent.right
            spacing: 8
            topPadding: 16

            ActionButton {
                id: cancelButton

                objectName: "cancelButton"
                text: "취소"

                onClicked: root.cancel()
            }

            ActionButton {
                id: createButton

                enabled: root.name !== "" && root.folder.toString() !== ""
                highlighted: true
                objectName: "createButton"
                text: "만들기"
                visible: !root.creating

                onClicked: root.reference.Create(root.name, root.folder)
            }
        }
    }
}
